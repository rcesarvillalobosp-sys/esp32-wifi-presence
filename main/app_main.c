/*
 * esp32-wifi-presence — detección de presencia y movimiento por Wi-Fi (CSI) con un ESP32.
 *
 * Flujo:
 *   router ──(respuestas al ping, 50/s)──▶ callback CSI ──cola──▶ tarea de detección
 *        ──▶ csi_presence (turbulencia, perfil, calibración, histéresis)
 *        ──▶ salidas: serie (JSON), LED, MQTT / Home Assistant
 *
 * Consola por USB a 115200 baudios (console.c): Improv Wi-Fi Serial para el instalador web y
 * órdenes de texto (calibrar, info, olvidar-wifi, reiniciar).
 *
 * Salida serie, una línea por segundo:
 *   {"t":12345,"estado":"presencia","mov":1.2e-05,"umbral_mov":5e-05,"pres":0.021,
 *    "umbral_pres":0.015,"rssi":-48,"pps":49.6,"perdidos":0,"cal":1.00}
 * y, si CONFIG_PRESENCE_RAW_CSI, una línea por paquete: CSI,<t_ms>,<rssi>,<a0>,…,<a63>
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "esp_log.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "presencia";

static csip_t s_det;
static volatile csip_state_t s_state = CSIP_STATE_CALIBRATING;
static volatile bool s_recalibrate;
static QueueHandle_t s_queue;

csip_state_t app_state(void)
{
    return s_state;
}

void app_request_calibration(void)
{
    s_recalibrate = true;
}

/** Subportadoras usadas: las 52 útiles del L-LTF menos la 1 (inválida en ESP32-C3/S3). */
static void subcarrier_mask(bool *mask)
{
    for (int k = 0; k < CSIP_MAX_SC; k++) mask[k] = (k >= 2 && k <= 26) || (k >= 38 && k <= 63);
}

static void start_calibration_countdown(void)
{
    s_state = CSIP_STATE_CALIBRATING;
    outputs_state(s_state);
    for (int s = 10; s > 0; s--) {
        ESP_LOGW(TAG, "calibración en %d s: deje la habitación vacía", s);
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    xQueueReset(s_queue); /* descarta los paquetes de la cuenta atrás */
    csip_start_calibration(&s_det, CONFIG_PRESENCE_CALIBRATION_S * CONFIG_PRESENCE_PING_RATE_HZ);
    ESP_LOGW(TAG, "calibrando durante %d s…", CONFIG_PRESENCE_CALIBRATION_S);
}

static void detector_task(void *arg)
{
    (void)arg;
    csi_packet_t p;
    float amp[CSIP_MAX_SC];
    uint32_t last_report = 0, last_rx = 0;
    int8_t last_rssi = 0;
    csip_result_t r = {0};
    char json[256];

    for (;;) {
        /* Solo se calibra con datos del router: sin red, la petición queda pendiente. */
        if (s_recalibrate && wifi_csi_connected()) {
            s_recalibrate = false;
            start_calibration_countdown();
        }
        if (xQueueReceive(s_queue, &p, pdMS_TO_TICKS(500)) == pdTRUE) {
            int n = csip_amplitudes(p.buf, p.len, amp, CSIP_MAX_SC);
            if (p.first_word_invalid && n >= 2) amp[0] = amp[1] = 0;
            last_rssi = p.rssi;
            r = csip_process(&s_det, amp, (uint16_t)n, p.t_ms);
#if CONFIG_PRESENCE_RAW_CSI
            printf("CSI,%lu,%d", (unsigned long)p.t_ms, p.rssi);
            for (int k = 0; k < n; k++) printf(",%.1f", amp[k]);
            printf("\n");
#endif
            if (r.changed) {
                if (s_det.calibrated && s_state == CSIP_STATE_CALIBRATING) {
                    const csip_calibration_t *c = csip_calibration(&s_det);
                    ESP_LOGI(TAG, "calibración terminada: umbral movimiento %.3g, presencia %.4f", c->motion_threshold, c->presence_threshold);
                    storage_save(c);
                }
                s_state = r.state;
                ESP_LOGI(TAG, "estado: %s", csip_state_name(r.state));
                outputs_state(r.state);
            }
        }

        uint32_t now = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
        if (now - last_report >= 1000) {
            uint32_t rx, dropped;
            wifi_csi_stats(&rx, &dropped);
            float pps = last_report ? (rx - last_rx) * 1000.0f / (float)(now - last_report) : 0;
            last_rx = rx;
            last_report = now;
            snprintf(json, sizeof(json),
                     "{\"t\":%lu,\"estado\":\"%s\",\"mov\":%.3g,\"umbral_mov\":%.3g,\"pres\":%.4f,\"umbral_pres\":%.4f,"
                     "\"rssi\":%d,\"pps\":%.1f,\"perdidos\":%lu,\"cal\":%.2f,\"wifi\":%s}",
                     (unsigned long)now, csip_state_name(s_state), r.motion_score, r.motion_threshold, r.presence_score,
                     r.presence_threshold, last_rssi, pps, (unsigned long)dropped,
                     s_det.calibrated ? 1.0f : r.calibration_progress, wifi_csi_connected() ? "true" : "false");
            printf("%s\n", json);
            static int every2 = 0;
            if (++every2 % 2 == 0) outputs_metrics(json);
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "esp32-wifi-presence: detección de presencia por CSI de Wi-Fi");
    storage_init();

    csip_config_t cfg;
    csip_default_config(&cfg);
    cfg.packet_rate_hz = CONFIG_PRESENCE_PING_RATE_HZ;
    cfg.motion_window = CONFIG_PRESENCE_PING_RATE_HZ;          /* 1 s */
    cfg.presence_window = 3 * CONFIG_PRESENCE_PING_RATE_HZ;    /* 3 s */
    cfg.eval_every = CONFIG_PRESENCE_PING_RATE_HZ / 5 ? CONFIG_PRESENCE_PING_RATE_HZ / 5 : 1; /* 5 por segundo */
    cfg.motion_k = CONFIG_PRESENCE_MOTION_K_X10 / 10.0f;
    cfg.presence_k = CONFIG_PRESENCE_PRESENCE_K_X10 / 10.0f;
    cfg.hold_ms = CONFIG_PRESENCE_HOLD_S * 1000;
    if (cfg.motion_window > CSIP_MOTION_WIN_MAX) cfg.motion_window = CSIP_MOTION_WIN_MAX;

    bool mask[CSIP_MAX_SC];
    subcarrier_mask(mask);
    ESP_ERROR_CHECK(csip_init(&s_det, &cfg, mask, CSIP_MAX_SC) == 0 ? ESP_OK : ESP_ERR_INVALID_ARG);

    csip_calibration_t cal;
    bool have_cal = storage_load(&cal) && csip_load_calibration(&s_det, &cal) == 0;
    s_state = have_cal ? CSIP_STATE_EMPTY : CSIP_STATE_CALIBRATING;

    s_queue = xQueueCreate(64, sizeof(csi_packet_t));
    outputs_init();
    wifi_csi_start(s_queue);
    console_start();
    if (!have_cal) app_request_calibration();
    xTaskCreate(detector_task, "deteccion", 6144, NULL, 5, NULL);
}
