/*
 * NVS: calibración (así no hay que vaciar la habitación en cada arranque) y red Wi-Fi.
 *
 * SPDX-License-Identifier: MIT
 */
#include "app.h"
#include "esp_log.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "storage";
#define NS "presence"
#define KEY "calib"

void storage_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
}

bool storage_load(csip_calibration_t *cal)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
    size_t size = sizeof(*cal);
    esp_err_t err = nvs_get_blob(h, KEY, cal, &size);
    nvs_close(h);
    if (err != ESP_OK || size != sizeof(*cal)) return false;
    ESP_LOGI(TAG, "calibración cargada (umbral movimiento %.3g, presencia %.4f)", cal->motion_threshold, cal->presence_threshold);
    return true;
}

void storage_save(const csip_calibration_t *cal)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_blob(h, KEY, cal, sizeof(*cal)) == ESP_OK && nvs_commit(h) == ESP_OK)
        ESP_LOGI(TAG, "calibración guardada en NVS");
    else
        ESP_LOGE(TAG, "no se pudo guardar la calibración");
    nvs_close(h);
}

/* Credenciales Wi-Fi recibidas por Improv (instalador web). Tienen prioridad sobre menuconfig. */
bool storage_wifi_load(char *ssid, size_t ssid_cap, char *pass, size_t pass_cap)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) != ESP_OK) return false;
    size_t a = ssid_cap, b = pass_cap;
    bool ok = nvs_get_str(h, "ssid", ssid, &a) == ESP_OK && nvs_get_str(h, "pass", pass, &b) == ESP_OK && ssid[0];
    nvs_close(h);
    return ok;
}

void storage_wifi_save(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
    if (nvs_set_str(h, "ssid", ssid) == ESP_OK && nvs_set_str(h, "pass", pass) == ESP_OK && nvs_commit(h) == ESP_OK)
        ESP_LOGI(TAG, "red Wi-Fi guardada en NVS");
    nvs_close(h);
}

void storage_wifi_erase(void)
{
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_erase_key(h, "ssid");
    nvs_erase_key(h, "pass");
    nvs_commit(h);
    nvs_close(h);
}
