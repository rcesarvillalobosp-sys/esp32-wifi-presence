/*
 * Consola por USB: Improv Wi-Fi Serial y órdenes de texto.
 *
 * Por el mismo puerto (115200 baudios) llegan dos cosas:
 *   - Tramas Improv (empiezan por "IMPROV"): ESP Web Tools las usa justo después de grabar el
 *     firmware para pedir la red Wi-Fi; también sirven para consultar el estado y buscar redes.
 *   - Órdenes de texto terminadas en salto de línea, que usa el panel web y cualquier terminal:
 *       calibrar      recalibra (cuenta atrás de 10 s; la habitación debe quedar vacía)
 *       info          responde {"info":{"firmware","version","chip","ssid","ip","wifi"}}
 *       olvidar-wifi  borra la red guardada y reinicia (la placa vuelve a esperar al instalador)
 *       reiniciar     reinicia la placa
 *
 * Las tramas Improv se escriben en binario directamente al controlador del puerto. El texto
 * (registros, JSON) va por stdout, que pasa por el mismo controlador, así no se mezclan a mitad.
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/task.h"
#include "improv.h"
#include "sdkconfig.h"

#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#define CONSOLE_PORT_OK 1
#elif CONFIG_ESP_CONSOLE_UART
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#define CONSOLE_PORT_OK 1
#else
#define CONSOLE_PORT_OK 0
#endif

static const char *TAG __attribute__((unused)) = "consola";

#if CONSOLE_PORT_OK

/* ───────────── Puerto ───────────── */

static bool port_init(void)
{
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) return false;
    usb_serial_jtag_vfs_use_driver();
#else
    if (uart_driver_install(CONFIG_ESP_CONSOLE_UART_NUM, 512, 0, 0, NULL, 0) != ESP_OK) return false;
    uart_vfs_dev_use_driver(CONFIG_ESP_CONSOLE_UART_NUM);
#endif
    return true;
}

static int port_read(uint8_t *buf, size_t cap)
{
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    return usb_serial_jtag_read_bytes(buf, cap, pdMS_TO_TICKS(100));
#else
    return uart_read_bytes(CONFIG_ESP_CONSOLE_UART_NUM, buf, cap, pdMS_TO_TICKS(100));
#endif
}

static void port_write(const uint8_t *buf, size_t n)
{
    fflush(stdout); /* que no quede una línea de texto a medias delante de la trama */
#if CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
    usb_serial_jtag_write_bytes(buf, n, pdMS_TO_TICKS(200));
#else
    uart_write_bytes(CONFIG_ESP_CONSOLE_UART_NUM, buf, n);
#endif
}

/* ───────────── Improv ───────────── */

static void send_byte(uint8_t type, uint8_t value)
{
    uint8_t f[IMPROV_MAX_FRAME];
    size_t n = improv_build_byte(type, value, f, sizeof(f));
    if (n) port_write(f, n);
}

static void send_result(uint8_t cmd, const char *const *strings, int count)
{
    uint8_t f[IMPROV_MAX_FRAME];
    size_t n = improv_build_result(cmd, strings, count, f, sizeof(f));
    if (n) port_write(f, n);
}

/* Esta placa no tiene servidor web, así que tras conectar no hay URL a la que redirigir. */
static void send_provisioned(uint8_t cmd)
{
    send_byte(IMPROV_TYPE_CURRENT_STATE, IMPROV_STATE_PROVISIONED);
    send_result(cmd, NULL, 0);
}

static void handle_rpc(const improv_frame_t *frame)
{
    improv_rpc_t rpc;
    if (improv_parse_rpc(frame, &rpc) != 0) {
        send_byte(IMPROV_TYPE_ERROR_STATE, IMPROV_ERROR_INVALID_RPC);
        return;
    }
    switch (rpc.command) {
    case IMPROV_CMD_WIFI_SETTINGS:
        send_byte(IMPROV_TYPE_ERROR_STATE, IMPROV_ERROR_NONE);
        send_byte(IMPROV_TYPE_CURRENT_STATE, IMPROV_STATE_PROVISIONING);
        if (wifi_csi_set_credentials(rpc.ssid, rpc.password)) {
            send_provisioned(IMPROV_CMD_WIFI_SETTINGS);
        } else {
            send_byte(IMPROV_TYPE_ERROR_STATE, IMPROV_ERROR_UNABLE_TO_CONNECT);
            send_byte(IMPROV_TYPE_CURRENT_STATE, IMPROV_STATE_READY);
        }
        break;

    case IMPROV_CMD_GET_CURRENT_STATE:
        send_byte(IMPROV_TYPE_ERROR_STATE, IMPROV_ERROR_NONE);
        if (wifi_csi_connected())
            send_provisioned(IMPROV_CMD_GET_CURRENT_STATE);
        else
            send_byte(IMPROV_TYPE_CURRENT_STATE, IMPROV_STATE_READY);
        break;

    case IMPROV_CMD_GET_DEVICE_INFO: {
        send_byte(IMPROV_TYPE_ERROR_STATE, IMPROV_ERROR_NONE);
        const char *info[] = {"esp32-wifi-presence", esp_app_get_description()->version, CONFIG_IDF_TARGET,
                              "Presencia Wi-Fi"};
        send_result(IMPROV_CMD_GET_DEVICE_INFO, info, 4);
        break;
    }

    case IMPROV_CMD_GET_WIFI_NETWORKS: {
        send_byte(IMPROV_TYPE_ERROR_STATE, IMPROV_ERROR_NONE);
        static wifi_ap_record_t aps[20];
        int n = wifi_csi_scan(aps, 20);
        for (int i = 0; i < n; i++) {
            char ssid[33] = "", rssi[8];
            memcpy(ssid, aps[i].ssid, 32);
            snprintf(rssi, sizeof(rssi), "%d", aps[i].rssi);
            const char *row[] = {ssid, rssi, aps[i].authmode == WIFI_AUTH_OPEN ? "NO" : "YES"};
            send_result(IMPROV_CMD_GET_WIFI_NETWORKS, row, 3);
        }
        send_result(IMPROV_CMD_GET_WIFI_NETWORKS, NULL, 0); /* lista vacía = fin */
        break;
    }

    default:
        send_byte(IMPROV_TYPE_ERROR_STATE, IMPROV_ERROR_UNKNOWN_RPC);
        break;
    }
}

/* ───────────── Órdenes de texto ───────────── */

/** Escribe s como cadena JSON (comillas y barras escapadas, sin caracteres de control). */
static void json_str(const char *s)
{
    putchar('"');
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') printf("\\%c", c);
        else if (c < 0x20) printf("\\u%04x", c);
        else putchar(c);
    }
    putchar('"');
}

static void print_info(void)
{
    char ssid[33], ip[16];
    wifi_csi_describe(ssid, sizeof(ssid), ip, sizeof(ip));
    printf("{\"info\":{\"firmware\":\"esp32-wifi-presence\",\"version\":");
    json_str(esp_app_get_description()->version);
    printf(",\"chip\":\"%s\",\"ssid\":", CONFIG_IDF_TARGET);
    json_str(ssid);
    printf(",\"ip\":\"%s\",\"wifi\":%s}}\n", ip, wifi_csi_connected() ? "true" : "false");
    fflush(stdout);
}

static void text_command(const char *line)
{
    if (strcmp(line, "calibrar") == 0) {
        if (wifi_csi_connected()) {
            ESP_LOGW(TAG, "recalibración solicitada por la consola");
        } else {
            ESP_LOGW(TAG, "recalibración pendiente: empezará al conectar con el router");
        }
        app_request_calibration();
    } else if (strcmp(line, "info") == 0) {
        print_info();
    } else if (strcmp(line, "olvidar-wifi") == 0) {
        storage_wifi_erase();
        ESP_LOGW(TAG, "red Wi-Fi borrada: reiniciando");
        vTaskDelay(pdMS_TO_TICKS(200));
        esp_restart();
    } else if (strcmp(line, "reiniciar") == 0) {
        ESP_LOGW(TAG, "reiniciando");
        vTaskDelay(pdMS_TO_TICKS(200));
        esp_restart();
    } else {
        ESP_LOGW(TAG, "orden desconocida \"%s\" (calibrar, info, olvidar-wifi, reiniciar)", line);
    }
}

static void console_task(void *arg)
{
    (void)arg;
    static improv_parser_t parser;
    improv_parser_init(&parser);
    char line[48];
    size_t len = 0;
    uint8_t buf[64];

    for (;;) {
        int n = port_read(buf, sizeof(buf));
        for (int i = 0; i < n; i++) {
            improv_frame_t frame;
            switch (improv_feed(&parser, buf[i], &frame)) {
            case IMPROV_FEED_FRAME:
                if (frame.type == IMPROV_TYPE_RPC) handle_rpc(&frame);
                break;
            case IMPROV_FEED_BAD_CHECKSUM:
                send_byte(IMPROV_TYPE_ERROR_STATE, IMPROV_ERROR_INVALID_RPC);
                break;
            case IMPROV_FEED_TEXT: {
                char c = (char)buf[i];
                if (c == '\n' || c == '\r') {
                    line[len] = 0;
                    if (len) text_command(line);
                    len = 0;
                } else if (len < sizeof(line) - 1 && c >= 0x20 && c < 0x7f) {
                    line[len++] = c;
                }
                break;
            }
            case IMPROV_FEED_CONSUMED:
                break;
            }
        }
    }
}

void console_start(void)
{
    if (!port_init()) {
        ESP_LOGE(TAG, "no se pudo abrir la consola para Improv");
        return;
    }
    xTaskCreate(console_task, "consola", 4096, NULL, 4, NULL);
}

#else /* sin consola */

void console_start(void)
{
}

#endif
