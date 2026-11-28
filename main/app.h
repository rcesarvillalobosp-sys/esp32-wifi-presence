/*
 * Interfaces entre los módulos del firmware.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "csi_presence.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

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

/* storage.c — calibración en NVS. */
void storage_init(void);
bool storage_load(csip_calibration_t *cal);
void storage_save(const csip_calibration_t *cal);

/* outputs.c — LED, botón y MQTT. */
void outputs_init(void);
void outputs_state(csip_state_t state);
void outputs_metrics(const char *json);

/* app_main.c — estado global. */
void app_request_calibration(void);
csip_state_t app_state(void);
