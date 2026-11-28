/*
 * Improv Wi-Fi por puerto serie (https://www.improv-wifi.com/serial/): construcción y lectura
 * de tramas. Es lo que usa ESP Web Tools para pedir la red Wi-Fi justo después de grabar.
 *
 * Trama:  "IMPROV" | versión (1) | tipo | longitud | datos[longitud] | suma
 *   suma = suma de todos los bytes anteriores (cabecera incluida) módulo 256.
 * Al enviar se añade un salto de línea tras la suma (el cliente lo ignora).
 *
 * El módulo no hace E/S: el firmware le pasa los bytes que llegan por la consola y escribe
 * las tramas que construye. Así se prueba en el ordenador (tests/test_improv.c).
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IMPROV_VERSION 1

/* Tipos de trama */
#define IMPROV_TYPE_CURRENT_STATE 0x01 /* placa → cliente */
#define IMPROV_TYPE_ERROR_STATE 0x02   /* placa → cliente */
#define IMPROV_TYPE_RPC 0x03           /* cliente → placa */
#define IMPROV_TYPE_RPC_RESULT 0x04    /* placa → cliente */

/* Estados */
#define IMPROV_STATE_READY 0x02        /* lista para recibir credenciales */
#define IMPROV_STATE_PROVISIONING 0x03 /* conectando con las credenciales recibidas */
#define IMPROV_STATE_PROVISIONED 0x04  /* conectada */

/* Errores */
#define IMPROV_ERROR_NONE 0x00
#define IMPROV_ERROR_INVALID_RPC 0x01
#define IMPROV_ERROR_UNKNOWN_RPC 0x02
#define IMPROV_ERROR_UNABLE_TO_CONNECT 0x03
#define IMPROV_ERROR_UNKNOWN 0xFF

/* Órdenes RPC */
#define IMPROV_CMD_WIFI_SETTINGS 0x01
#define IMPROV_CMD_GET_CURRENT_STATE 0x02
#define IMPROV_CMD_GET_DEVICE_INFO 0x03
#define IMPROV_CMD_GET_WIFI_NETWORKS 0x04

/** Tamaño máximo de una trama: 9 de cabecera + 255 de datos + suma + salto de línea. */
#define IMPROV_MAX_FRAME (9 + 255 + 2)

/** Estado del lector de tramas. */
typedef struct {
    uint8_t buf[9 + 255 + 1];
    uint16_t n;
} improv_parser_t;

/** Una trama recibida y validada. */
typedef struct {
    uint8_t type;
    uint8_t len;
    const uint8_t *data; /* apunta dentro del parser: válido hasta el siguiente byte */
} improv_frame_t;

/** Resultado de improv_feed(). */
typedef enum {
    IMPROV_FEED_CONSUMED = 0, /* el byte forma parte de una trama en curso */
    IMPROV_FEED_TEXT,         /* el byte no es de Improv: es texto normal de la consola */
    IMPROV_FEED_FRAME,        /* trama completa y correcta en *out */
    IMPROV_FEED_BAD_CHECKSUM, /* trama completa con la suma mal: se descarta */
} improv_feed_result_t;

/** Una orden RPC ya interpretada. */
typedef struct {
    uint8_t command;
    char ssid[33];     /* solo IMPROV_CMD_WIFI_SETTINGS */
    char password[65]; /* solo IMPROV_CMD_WIFI_SETTINGS */
} improv_rpc_t;

void improv_parser_init(improv_parser_t *p);

/**
 * Pasa un byte recibido por la consola. Los bytes que no pertenecen a una trama se devuelven
 * como IMPROV_FEED_TEXT para que el firmware los trate como órdenes de texto.
 */
improv_feed_result_t improv_feed(improv_parser_t *p, uint8_t byte, improv_frame_t *out);

/**
 * Interpreta los datos de una trama IMPROV_TYPE_RPC.
 * @return 0 si es correcta; -1 si está mal formada (responder IMPROV_ERROR_INVALID_RPC).
 *         Una orden desconocida devuelve 0 con su número en rpc->command.
 */
int improv_parse_rpc(const improv_frame_t *frame, improv_rpc_t *rpc);

/** Construye una trama en out (con la suma y el salto de línea). @return bytes, 0 si no cabe. */
size_t improv_build(uint8_t type, const uint8_t *data, uint8_t len, uint8_t *out, size_t cap);

/** Trama de estado o de error (un byte de datos). */
size_t improv_build_byte(uint8_t type, uint8_t value, uint8_t *out, size_t cap);

/**
 * Trama de resultado RPC: orden respondida y lista de cadenas (cada una con su longitud).
 * Las cadenas que no caben en los 255 bytes de datos se omiten.
 */
size_t improv_build_result(uint8_t command, const char *const *strings, int count, uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif
