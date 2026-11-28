/*
 * Improv Wi-Fi Serial: tramas y parser. Ver include/improv.h.
 *
 * SPDX-License-Identifier: MIT
 */
#include "improv.h"

#include <string.h>

static const uint8_t HEADER[6] = {'I', 'M', 'P', 'R', 'O', 'V'};

void improv_parser_init(improv_parser_t *p)
{
    p->n = 0;
}

improv_feed_result_t improv_feed(improv_parser_t *p, uint8_t b, improv_frame_t *out)
{
    if (p->n < sizeof(HEADER)) {
        if (b == HEADER[p->n]) {
            p->buf[p->n++] = b;
            return IMPROV_FEED_CONSUMED;
        }
        /* Cabecera rota: se descarta lo acumulado; el byte puede empezar otra trama. */
        p->n = 0;
        if (b == HEADER[0]) {
            p->buf[p->n++] = b;
            return IMPROV_FEED_CONSUMED;
        }
        return IMPROV_FEED_TEXT;
    }

    p->buf[p->n++] = b;
    if (p->n == 7 && b != IMPROV_VERSION) { /* versión desconocida */
        p->n = 0;
        return IMPROV_FEED_CONSUMED;
    }
    if (p->n < 9) return IMPROV_FEED_CONSUMED;

    uint16_t total = (uint16_t)(9 + p->buf[8] + 1);
    if (p->n < total) return IMPROV_FEED_CONSUMED;

    uint8_t sum = 0;
    for (uint16_t i = 0; i < total - 1; i++) sum = (uint8_t)(sum + p->buf[i]);
    p->n = 0;
    if (sum != p->buf[total - 1]) return IMPROV_FEED_BAD_CHECKSUM;
    out->type = p->buf[7];
    out->len = p->buf[8];
    out->data = &p->buf[9];
    return IMPROV_FEED_FRAME;
}

int improv_parse_rpc(const improv_frame_t *f, improv_rpc_t *rpc)
{
    memset(rpc, 0, sizeof(*rpc));
    if (f->type != IMPROV_TYPE_RPC || f->len < 2) return -1;
    const uint8_t *d = f->data;
    uint8_t n = d[1];
    if (2 + n > f->len) return -1;
    rpc->command = d[0];
    if (rpc->command != IMPROV_CMD_WIFI_SETTINGS) return 0;

    const uint8_t *q = d + 2;
    if (n < 2) return -1;
    uint8_t ssid_len = q[0];
    if (ssid_len == 0 || ssid_len > 32 || 1 + ssid_len + 1 > n) return -1;
    uint8_t pass_len = q[1 + ssid_len];
    if (pass_len > 64 || 2 + ssid_len + pass_len > n) return -1;
    memcpy(rpc->ssid, q + 1, ssid_len);
    memcpy(rpc->password, q + 2 + ssid_len, pass_len);
    return 0;
}

size_t improv_build(uint8_t type, const uint8_t *data, uint8_t len, uint8_t *out, size_t cap)
{
    size_t total = 9 + (size_t)len + 2;
    if (cap < total) return 0;
    memcpy(out, HEADER, sizeof(HEADER));
    out[6] = IMPROV_VERSION;
    out[7] = type;
    out[8] = len;
    if (len) memcpy(out + 9, data, len);
    uint8_t sum = 0;
    for (size_t i = 0; i < 9 + (size_t)len; i++) sum = (uint8_t)(sum + out[i]);
    out[9 + len] = sum;
    out[10 + len] = '\n';
    return total;
}

size_t improv_build_byte(uint8_t type, uint8_t value, uint8_t *out, size_t cap)
{
    return improv_build(type, &value, 1, out, cap);
}

size_t improv_build_result(uint8_t command, const char *const *strings, int count, uint8_t *out, size_t cap)
{
    uint8_t d[255];
    size_t o = 2;
    for (int i = 0; i < count; i++) {
        size_t l = strlen(strings[i]);
        if (o + 1 + l > sizeof(d)) continue;
        d[o++] = (uint8_t)l;
        memcpy(d + o, strings[i], l);
        o += l;
    }
    d[0] = command;
    d[1] = (uint8_t)(o - 2);
    return improv_build(IMPROV_TYPE_RPC_RESULT, d, (uint8_t)o, out, cap);
}
