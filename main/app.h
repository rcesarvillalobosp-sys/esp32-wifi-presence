/*
 * Interfaces entre los módulos del firmware.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "csi_presence.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_wifi_types.h"

/** Bytes de CSI que se guardan por paquete: el L-LTF de 20 MHz (64 subportadoras × 2). */
#define CSI_MAX_BYTES 128

/** Un paquete de CSI copiado desde el callback del Wi-Fi a la tarea de detección. */
typedef struct {
    int8_t buf[CSI_MAX_BYTES];
    uint16_t len;
    int8_t rssi;
    bool first_word_invalid;
    uint32_t t_ms;
} csi_packet_t;

/* wifi_csi.c — Wi-Fi en modo estación, CSI y ping al router. */
void wifi_csi_start(QueueHandle_t queue);
void wifi_csi_stats(uint32_t *received, uint32_t *dropped);
bool wifi_csi_connected(void);
/** ¿Hay una red configurada (NVS o menuconfig)? Sin ella la placa espera al instalador web. */
bool wifi_csi_has_credentials(void);
/** Prueba una red nueva (hasta 20 s). Si conecta la guarda en NVS; si no, vuelve a la anterior. */
bool wifi_csi_set_credentials(const char *ssid, const char *password);
/** Busca redes. Devuelve cuántas dejó en out (sin repetir SSID ni redes ocultas). */
int wifi_csi_scan(wifi_ap_record_t *out, int max);
/** SSID e IP actuales (cadenas vacías si no está conectada). */
void wifi_csi_describe(char *ssid, size_t ssid_cap, char *ip, size_t ip_cap);

/* storage.c — calibración en NVS. */
void storage_init(void);
bool storage_load(csip_calibration_t *cal);
void storage_save(const csip_calibration_t *cal);
bool storage_wifi_load(char *ssid, size_t ssid_cap, char *pass, size_t pass_cap);
void storage_wifi_save(const char *ssid, const char *pass);
void storage_wifi_erase(void);

/* console.c — Improv Wi-Fi Serial y órdenes de texto por la consola (USB). */
void console_start(void);

/* outputs.c — LED, botón y MQTT. */
void outputs_init(void);
void outputs_state(csip_state_t state);
void outputs_metrics(const char *json);

/* app_main.c — estado global. */
void app_request_calibration(void);
csip_state_t app_state(void);
