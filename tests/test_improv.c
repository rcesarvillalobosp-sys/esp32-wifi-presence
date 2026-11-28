/*
 * Pruebas del protocolo Improv Wi-Fi Serial (components/improv_serial).
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>

#include "improv.h"

static int s_fail, s_total;
#define CHECK(cond, msg)                                    \
    do {                                                    \
        s_total++;                                          \
        if (cond) {                                         \
            printf("  ok   %s\n", msg);                     \
        } else {                                            \
            printf("  FALLO %s (línea %d)\n", msg, __LINE__); \
            s_fail++;                                       \
        }                                                   \
    } while (0)

/* Suma calculada aparte, a mano, según la especificación. */
static unsigned spec_sum(const unsigned char *b, size_t n)
{
    unsigned s = 0;
    for (size_t i = 0; i < n; i++) s += b[i];
    return s & 0xFF;
}

/* Trama RPC "enviar Wi-Fi" del ejemplo de la especificación: 01 1E 0C MyWirelessAP 10 mysecurepassword */
static size_t spec_example(unsigned char *out)
{
    unsigned char d[32];
    size_t o = 0;
    d[o++] = 0x01;
    d[o++] = 0x1E;
    d[o++] = 0x0C;
    memcpy(d + o, "MyWirelessAP", 12), o += 12;
    d[o++] = 0x10;
    memcpy(d + o, "mysecurepassword", 16), o += 16;
    memcpy(out, "IMPROV", 6);
    out[6] = 1;
    out[7] = 0x03;
    out[8] = (unsigned char)o;
    memcpy(out + 9, d, o);
    out[9 + o] = (unsigned char)spec_sum(out, 9 + o);
    return 10 + o;
}

static improv_feed_result_t feed_all(improv_parser_t *p, const unsigned char *b, size_t n, improv_frame_t *f, int *text)
{
    improv_feed_result_t last = IMPROV_FEED_CONSUMED;
    for (size_t i = 0; i < n; i++) {
        improv_feed_result_t r = improv_feed(p, b[i], f);
        if (r == IMPROV_FEED_TEXT && text) (*text)++;
        if (r == IMPROV_FEED_FRAME || r == IMPROV_FEED_BAD_CHECKSUM) last = r;
    }
    return last;
}

int main(void)
{
    printf("Improv Wi-Fi Serial\n");
    improv_parser_t p;
    improv_frame_t f;
    improv_rpc_t rpc;
    unsigned char pkt[300];

    /* 1. El ejemplo de la especificación se interpreta bien. */
    improv_parser_init(&p);
    size_t n = spec_example(pkt);
    CHECK(feed_all(&p, pkt, n, &f, NULL) == IMPROV_FEED_FRAME, "ejemplo de la especificación: trama válida");
    CHECK(f.type == IMPROV_TYPE_RPC && f.len == 32, "tipo RPC y longitud 32");
    CHECK(improv_parse_rpc(&f, &rpc) == 0 && rpc.command == IMPROV_CMD_WIFI_SETTINGS, "orden: enviar Wi-Fi");
    CHECK(strcmp(rpc.ssid, "MyWirelessAP") == 0 && strcmp(rpc.password, "mysecurepassword") == 0, "SSID y contraseña");

    /* 2. Texto de la consola mezclado: se devuelve como texto y no rompe la trama. */
    improv_parser_init(&p);
    int text = 0;
    const char *ruido = "calibrar\nIMPRO";
    feed_all(&p, (const unsigned char *)ruido, strlen(ruido), &f, &text);
    CHECK(text == 9, "los 9 bytes de 'calibrar\\n' salen como texto");
    CHECK(feed_all(&p, pkt, n, &f, NULL) == IMPROV_FEED_FRAME, "trama válida tras una cabecera incompleta");

    /* 3. Suma incorrecta: se descarta. */
    improv_parser_init(&p);
    pkt[n - 1] ^= 0x5A;
    CHECK(feed_all(&p, pkt, n, &f, NULL) == IMPROV_FEED_BAD_CHECKSUM, "suma incorrecta detectada");
    pkt[n - 1] ^= 0x5A;

    /* 4. Las tramas construidas tienen la suma de la especificación y se leen de vuelta. */
    unsigned char out[IMPROV_MAX_FRAME];
    size_t m = improv_build_byte(IMPROV_TYPE_CURRENT_STATE, IMPROV_STATE_PROVISIONED, out, sizeof(out));
    CHECK(m == 12 && memcmp(out, "IMPROV\x01\x01\x01\x04", 10) == 0, "estado 'conectada': cabecera y datos");
    CHECK(out[10] == spec_sum(out, 10) && out[11] == '\n', "estado: suma y salto de línea");

    const char *info[] = {"esp32-wifi-presence", "1.1.0", "esp32s3", "Presencia Wi-Fi"};
    m = improv_build_result(IMPROV_CMD_GET_DEVICE_INFO, info, 4, out, sizeof(out));
    improv_parser_init(&p);
    CHECK(feed_all(&p, out, m - 1, &f, NULL) == IMPROV_FEED_FRAME, "resultado RPC releído");
    CHECK(f.type == IMPROV_TYPE_RPC_RESULT && f.data[0] == IMPROV_CMD_GET_DEVICE_INFO, "resultado de 'información'");
    CHECK(f.data[1] == f.len - 2 && f.data[2] == 19 && memcmp(f.data + 3, "esp32-wifi-presence", 19) == 0,
          "cadenas con su longitud");

    m = improv_build_result(IMPROV_CMD_GET_WIFI_NETWORKS, NULL, 0, out, sizeof(out));
    CHECK(m == 13 && out[8] == 2 && out[10] == 0, "lista vacía (fin del escaneo)");

    /* 5. RPC mal formadas. */
    unsigned char bad[] = {IMPROV_CMD_WIFI_SETTINGS, 5, 10, 'a', 'b', 'c', 0};
    m = improv_build(IMPROV_TYPE_RPC, bad, sizeof(bad), out, sizeof(out));
    improv_parser_init(&p);
    feed_all(&p, out, m, &f, NULL);
    CHECK(improv_parse_rpc(&f, &rpc) == -1, "SSID más largo que los datos: inválida");

    unsigned char unk[] = {0x42, 0};
    m = improv_build(IMPROV_TYPE_RPC, unk, sizeof(unk), out, sizeof(out));
    improv_parser_init(&p);
    feed_all(&p, out, m, &f, NULL);
    CHECK(improv_parse_rpc(&f, &rpc) == 0 && rpc.command == 0x42, "orden desconocida: se informa su número");

    printf("%d/%d comprobaciones correctas\n", s_total - s_fail, s_total);
    return s_fail ? 1 : 0;
}
