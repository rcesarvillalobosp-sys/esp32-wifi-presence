idf_component_register(
    SRCS "app_main.c" "wifi_csi.c" "storage.c" "outputs.c" "console.c"
    INCLUDE_DIRS "."
    REQUIRES csi_presence improv_serial esp_app_format esp_wifi esp_netif esp_event esp_timer nvs_flash driver mqtt lwip
)
