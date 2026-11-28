# Biblioteca del algoritmo: componente del ESP-IDF en el firmware y biblioteca normal en el
# ordenador (pruebas en tests/).
if(ESP_PLATFORM)
    idf_component_register(SRCS "csi_presence.c" INCLUDE_DIRS "include")
else()
    add_library(csi_presence STATIC csi_presence.c)
    target_include_directories(csi_presence PUBLIC include)
    target_link_libraries(csi_presence PUBLIC m)
endif()
