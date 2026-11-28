/*
 * Salidas: LED de estado, botón de recalibración y MQTT (con descubrimiento de Home Assistant).
 *
 * LED: apagado = vacío; encendido = presencia; parpadeo lento = movimiento; parpadeo rápido =
 * calibrando. Botón: 3 s pulsado = recalibrar.
 *
 * MQTT (si está activado en menuconfig), con <prefijo> = CONFIG_PRESENCE_MQTT_PREFIX:
 *   <prefijo>/estado      "vacio" | "presencia" | "movimiento" | "calibrando"   (retenido)
 *   <prefijo>/metricas    JSON con puntuaciones, umbrales, RSSI y paquetes/s     (cada 2 s)
 *   <prefijo>/disponible  "online" | "offline" (último mensaje)                 (retenido)
 *   <prefijo>/cmd         "calibrar" → recalibra (sala vacía)
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#if CONFIG_PRESENCE_MQTT_ENABLE
#include "mqtt_client.h"
#endif

static const char *TAG __attribute__((unused)) = "outputs";

/* ───────────── LED ───────────── */

#if CONFIG_PRESENCE_LED_GPIO >= 0
static void led_task(void *arg)
{
    (void)arg;
    bool on = false;
    for (;;) {
        csip_state_t s = app_state();
        int period_ms = s == CSIP_STATE_CALIBRATING ? 125 : s == CSIP_STATE_MOTION ? 500 : 0;
        if (period_ms) {
            on = !on;
            gpio_set_level(CONFIG_PRESENCE_LED_GPIO, on);
            vTaskDelay(pdMS_TO_TICKS(period_ms));
        } else {
            gpio_set_level(CONFIG_PRESENCE_LED_GPIO, s == CSIP_STATE_PRESENCE);
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}
#endif

/* ───────────── Botón ───────────── */

#if CONFIG_PRESENCE_BUTTON_GPIO >= 0
static void button_task(void *arg)
{
    (void)arg;
    int held_ms = 0;
    bool fired = false;
    for (;;) {
        if (gpio_get_level(CONFIG_PRESENCE_BUTTON_GPIO) == 0) {
            held_ms += 50;
            if (held_ms >= 3000 && !fired) {
                fired = true;
                ESP_LOGI(TAG, "botón: recalibración solicitada");
                app_request_calibration();
            }
        } else {
            held_ms = 0;
            fired = false;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
#endif

/* ───────────── MQTT ───────────── */

#if CONFIG_PRESENCE_MQTT_ENABLE
static esp_mqtt_client_handle_t s_mqtt;
static volatile bool s_mqtt_up;
static char s_dev_id[24];
static char t_state[96], t_metrics[96], t_avail[96], t_cmd[96];

static void publish_discovery(void)
{
#if CONFIG_PRESENCE_HA_DISCOVERY
    char topic[128], payload[768];
    const char *kinds[2][4] = {
        {"presence", "Presencia", "occupancy", "{{ 'ON' if value in ['presencia', 'movimiento'] else 'OFF' }}"},
        {"motion", "Movimiento", "motion", "{{ 'ON' if value == 'movimiento' else 'OFF' }}"},
    };
    for (int i = 0; i < 2; i++) {
        snprintf(topic, sizeof(topic), "homeassistant/binary_sensor/%s_%s/config", s_dev_id, kinds[i][0]);
        snprintf(payload, sizeof(payload),
                 "{\"name\":\"%s\",\"unique_id\":\"%s_%s\",\"device_class\":\"%s\",\"state_topic\":\"%s\","
                 "\"value_template\":\"%s\",\"availability_topic\":\"%s\","
                 "\"device\":{\"identifiers\":[\"%s\"],\"name\":\"Sensor Wi-Fi de presencia\",\"model\":\"ESP32 CSI\","
                 "\"manufacturer\":\"esp32-wifi-presence\"}}",
                 kinds[i][1], s_dev_id, kinds[i][0], kinds[i][2], t_state, kinds[i][3], t_avail, s_dev_id);
        esp_mqtt_client_publish(s_mqtt, topic, payload, 0, 1, 1);
    }
#endif
}

static void mqtt_event(void *args, esp_event_base_t base, int32_t id, void *data)
{
    (void)args;
    (void)base;
    esp_mqtt_event_handle_t e = (esp_mqtt_event_handle_t)data;
    switch ((esp_mqtt_event_id_t)id) {
    case MQTT_EVENT_CONNECTED:
        s_mqtt_up = true;
        ESP_LOGI(TAG, "MQTT conectado");
        esp_mqtt_client_publish(s_mqtt, t_avail, "online", 0, 1, 1);
        publish_discovery();
        esp_mqtt_client_subscribe(s_mqtt, t_cmd, 1);
        outputs_state(app_state());
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_mqtt_up = false;
        ESP_LOGW(TAG, "MQTT desconectado");
        break;
    case MQTT_EVENT_DATA:
        if (e->topic_len == (int)strlen(t_cmd) && strncmp(e->topic, t_cmd, e->topic_len) == 0 && e->data_len == 8 &&
            strncmp(e->data, "calibrar", 8) == 0)
            app_request_calibration();
        break;
    default:
        break;
    }
}

static void mqtt_start(void)
{
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_dev_id, sizeof(s_dev_id), "wifipres_%02x%02x%02x", mac[3], mac[4], mac[5]);
    snprintf(t_state, sizeof(t_state), "%s/estado", CONFIG_PRESENCE_MQTT_PREFIX);
    snprintf(t_metrics, sizeof(t_metrics), "%s/metricas", CONFIG_PRESENCE_MQTT_PREFIX);
    snprintf(t_avail, sizeof(t_avail), "%s/disponible", CONFIG_PRESENCE_MQTT_PREFIX);
    snprintf(t_cmd, sizeof(t_cmd), "%s/cmd", CONFIG_PRESENCE_MQTT_PREFIX);

    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = CONFIG_PRESENCE_MQTT_URI,
        .credentials.client_id = s_dev_id,
        .session.last_will.topic = t_avail,
        .session.last_will.msg = "offline",
        .session.last_will.qos = 1,
        .session.last_will.retain = 1,
    };
    if (strlen(CONFIG_PRESENCE_MQTT_USER) > 0) {
        cfg.credentials.username = CONFIG_PRESENCE_MQTT_USER;
        cfg.credentials.authentication.password = CONFIG_PRESENCE_MQTT_PASSWORD;
    }
    s_mqtt = esp_mqtt_client_init(&cfg);
    esp_mqtt_client_register_event(s_mqtt, ESP_EVENT_ANY_ID, mqtt_event, NULL);
    esp_mqtt_client_start(s_mqtt);
}
#endif

/* ───────────── API ───────────── */

void outputs_init(void)
{
#if CONFIG_PRESENCE_LED_GPIO >= 0
    gpio_reset_pin(CONFIG_PRESENCE_LED_GPIO);
    gpio_set_direction(CONFIG_PRESENCE_LED_GPIO, GPIO_MODE_OUTPUT);
    xTaskCreate(led_task, "led", 2048, NULL, 2, NULL);
#endif
#if CONFIG_PRESENCE_BUTTON_GPIO >= 0
    gpio_reset_pin(CONFIG_PRESENCE_BUTTON_GPIO);
    gpio_set_direction(CONFIG_PRESENCE_BUTTON_GPIO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(CONFIG_PRESENCE_BUTTON_GPIO, GPIO_PULLUP_ONLY);
    xTaskCreate(button_task, "boton", 2048, NULL, 2, NULL);
#endif
#if CONFIG_PRESENCE_MQTT_ENABLE
    mqtt_start();
#endif
}

void outputs_state(csip_state_t state)
{
#if CONFIG_PRESENCE_MQTT_ENABLE
    if (s_mqtt_up) esp_mqtt_client_publish(s_mqtt, t_state, csip_state_name(state), 0, 1, 1);
#else
    (void)state;
#endif
}

void outputs_metrics(const char *json)
{
#if CONFIG_PRESENCE_MQTT_ENABLE
    if (s_mqtt_up) esp_mqtt_client_publish(s_mqtt, t_metrics, json, 0, 0, 0);
#else
    (void)json;
#endif
}
