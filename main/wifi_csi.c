/*
 * Wi-Fi en modo estación, captura de CSI y generación de tráfico.
 *
 * El ESP32 se conecta al router y le hace ping a ritmo fijo. Cada respuesta del router llega
 * con su Channel State Information (CSI): amplitud y fase de cada subportadora OFDM, que cambian
 * cuando una persona altera los caminos de propagación entre router y placa. Solo se aceptan
 * paquetes cuyo transmisor es el router (BSSID), así otras estaciones no contaminan la medida.
 *
 * La red sale de la NVS (la que envió el instalador web por Improv) o, si no hay, de menuconfig.
 * Sin ninguna, la placa no intenta conectar y espera a recibirla por la consola.
 *
 * El callback del CSI corre en la tarea del Wi-Fi: solo copia el paquete a una cola; el cálculo
 * se hace en la tarea de detección (recomendación de Espressif).
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "lwip/ip_addr.h"
#include "ping/ping_sock.h"
#include "sdkconfig.h"

static const char *TAG = "wifi_csi";

static QueueHandle_t s_queue;
static uint8_t s_bssid[6];
static volatile bool s_have_bssid;
static esp_ping_handle_t s_ping;
static volatile uint32_t s_received, s_dropped;
static EventGroupHandle_t s_events;
#define BIT_GOT_IP BIT0
static volatile bool s_have_credentials; /* hay red configurada: reconectar al perderla */
static volatile bool s_hold;             /* cambiando de red: no reconectar todavía */
static char s_ip[16];

/** Copia SSID (32) o clave (64) a wifi_config_t: si ocupa el campo entero no lleva terminador. */
static void put_field(uint8_t *dst, size_t cap, const char *src)
{
    memset(dst, 0, cap);
    memcpy(dst, src, strnlen(src, cap));
}

static void csi_rx(void *ctx, wifi_csi_info_t *info)
{
    (void)ctx;
    if (!info || !info->buf || !s_have_bssid || memcmp(info->mac, s_bssid, 6) != 0) return;
    csi_packet_t p;
    uint16_t len = info->len > CSI_MAX_BYTES ? CSI_MAX_BYTES : info->len;
    memcpy(p.buf, info->buf, len);
    p.len = len;
    p.rssi = info->rx_ctrl.rssi;
    p.first_word_invalid = info->first_word_invalid;
    p.t_ms = (uint32_t)(esp_timer_get_time() / 1000);
    s_received++;
    if (xQueueSend(s_queue, &p, 0) != pdTRUE) s_dropped++;
}

static void ping_stop(void)
{
    if (!s_ping) return;
    esp_ping_stop(s_ping);
    esp_ping_delete_session(s_ping);
    s_ping = NULL;
}

/** Ping continuo a la puerta de enlace: cada respuesta es un paquete con CSI. */
static void ping_start(uint32_t gateway)
{
    ping_stop();
    esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
    ip_addr_t target = IPADDR4_INIT(gateway);
    cfg.target_addr = target;
    cfg.count = ESP_PING_COUNT_INFINITE;
    cfg.interval_ms = 1000 / CONFIG_PRESENCE_PING_RATE_HZ;
    cfg.timeout_ms = 1000;
    cfg.data_size = 1;
    cfg.task_stack_size = 3072;
    esp_ping_callbacks_t cbs = {0};
    if (esp_ping_new_session(&cfg, &cbs, &s_ping) == ESP_OK) {
        esp_ping_start(s_ping);
        ESP_LOGI(TAG, "ping a la puerta de enlace cada %u ms", (unsigned)cfg.interval_ms);
    } else {
        ESP_LOGE(TAG, "no se pudo crear la sesión de ping");
    }
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_have_credentials) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_have_bssid = false;
        s_ip[0] = 0;
        xEventGroupClearBits(s_events, BIT_GOT_IP);
        ping_stop();
        if (s_have_credentials && !s_hold) {
            ESP_LOGW(TAG, "desconectado del router: reintentando");
            esp_wifi_connect();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *e = (const ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&e->ip_info.ip));
        xEventGroupSetBits(s_events, BIT_GOT_IP);
        wifi_ap_record_t ap;
        if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
            memcpy(s_bssid, ap.bssid, sizeof(s_bssid));
            s_have_bssid = true;
            ESP_LOGI(TAG, "conectado: IP " IPSTR ", canal %d, RSSI %d dBm", IP2STR(&e->ip_info.ip), ap.primary, ap.rssi);
        }
        ping_start(e->ip_info.gw.addr);
    }
}

void wifi_csi_start(QueueHandle_t queue)
{
    s_queue = queue;
    s_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));

    wifi_config_t wc = {0};
    char ssid[33] = "", pass[65] = "";
    if (storage_wifi_load(ssid, sizeof(ssid), pass, sizeof(pass))) {
        ESP_LOGI(TAG, "red guardada: \"%s\"", ssid);
    } else {
        strlcpy(ssid, CONFIG_PRESENCE_WIFI_SSID, sizeof(ssid));
        strlcpy(pass, CONFIG_PRESENCE_WIFI_PASSWORD, sizeof(pass));
    }
    s_have_credentials = ssid[0] != 0;
    if (!s_have_credentials)
        ESP_LOGW(TAG, "sin red Wi-Fi configurada: envíela con el instalador web (Improv) o en menuconfig");
    put_field(wc.sta.ssid, sizeof(wc.sta.ssid), ssid);
    put_field(wc.sta.password, sizeof(wc.sta.password), pass);
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM)); /* la red la guarda storage.c */
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());
    /* Sin ahorro de energía: el ritmo de paquetes (y del CSI) debe ser estable. */
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

    /* Solo el L-LTF (64 subportadoras de 20 MHz): presente en todos los paquetes OFDM. */
    wifi_csi_config_t csi = {
        .lltf_en = true,
        .htltf_en = false,
        .stbc_htltf2_en = false,
        .ltf_merge_en = false,
        .channel_filter_en = false,
        .manu_scale = false,
        .shift = 0,
    };
    ESP_ERROR_CHECK(esp_wifi_set_csi_config(&csi));
    ESP_ERROR_CHECK(esp_wifi_set_csi_rx_cb(csi_rx, NULL));
    ESP_ERROR_CHECK(esp_wifi_set_csi(true));
}

void wifi_csi_stats(uint32_t *received, uint32_t *dropped)
{
    *received = s_received;
    *dropped = s_dropped;
}

bool wifi_csi_connected(void)
{
    return s_have_bssid;
}

bool wifi_csi_has_credentials(void)
{
    return s_have_credentials;
}

/** Cambia de red sin que el gestor de eventos reconecte a la anterior entretanto. */
static void apply_config(const wifi_config_t *wc, bool connect)
{
    s_hold = true;
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(300));
    xEventGroupClearBits(s_events, BIT_GOT_IP);
    esp_wifi_set_config(WIFI_IF_STA, (wifi_config_t *)wc);
    s_hold = false;
    if (connect) esp_wifi_connect();
}

bool wifi_csi_set_credentials(const char *ssid, const char *password)
{
    wifi_config_t old = {0}, wc = {0};
    esp_wifi_get_config(WIFI_IF_STA, &old);
    bool had = s_have_credentials;
    put_field(wc.sta.ssid, sizeof(wc.sta.ssid), ssid);
    put_field(wc.sta.password, sizeof(wc.sta.password), password);

    ESP_LOGI(TAG, "probando la red \"%s\"", ssid);
    s_have_credentials = true;
    apply_config(&wc, true);
    EventBits_t bits = xEventGroupWaitBits(s_events, BIT_GOT_IP, pdFALSE, pdTRUE, pdMS_TO_TICKS(20000));
    if (bits & BIT_GOT_IP) {
        storage_wifi_save(ssid, password);
        return true;
    }
    ESP_LOGW(TAG, "no se pudo conectar a \"%s\": se mantiene la red anterior", ssid);
    s_have_credentials = had;
    apply_config(&old, had);
    return false;
}

int wifi_csi_scan(wifi_ap_record_t *out, int max)
{
    wifi_scan_config_t sc = {0};
    if (esp_wifi_scan_start(&sc, true) != ESP_OK) return 0;
    uint16_t n = 0;
    esp_wifi_scan_get_ap_num(&n);
    static wifi_ap_record_t all[32];
    uint16_t got = n > 32 ? 32 : n;
    if (esp_wifi_scan_get_ap_records(&got, all) != ESP_OK) return 0;
    int k = 0;
    for (int i = 0; i < got && k < max; i++) { /* vienen ordenadas por RSSI: la primera de cada SSID es la mejor */
        if (!all[i].ssid[0]) continue;
        bool dup = false;
        for (int j = 0; j < k && !dup; j++) dup = memcmp(out[j].ssid, all[i].ssid, sizeof(all[i].ssid)) == 0;
        if (!dup) out[k++] = all[i];
    }
    return k;
}

void wifi_csi_describe(char *ssid, size_t ssid_cap, char *ip, size_t ip_cap)
{
    wifi_config_t wc = {0};
    esp_wifi_get_config(WIFI_IF_STA, &wc);
    char tmp[33] = "";
    if (s_have_credentials) memcpy(tmp, wc.sta.ssid, 32);
    strlcpy(ssid, tmp, ssid_cap);
    strlcpy(ip, s_ip, ip_cap);
}
