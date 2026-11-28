# Protocolo Improv Wi-Fi Serial (tramas y parser), C99 portable: componente del ESP-IDF en el
# firmware y biblioteca normal en el ordenador (pruebas en tests/).
if(ESP_PLATFORM)
    idf_component_register(SRCS "improv.c" INCLUDE_DIRS "include")
else()
    add_library(improv_serial STATIC improv.c)
    target_include_directories(improv_serial PUBLIC include)
endif()
