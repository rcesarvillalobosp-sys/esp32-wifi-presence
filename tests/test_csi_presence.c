/*
 * Pruebas de csi_presence en el ordenador (sin ESP32).
 *
 * Las señales son SINTÉTICAS y sirven para comprobar la lógica del detector (calibración,
 * umbrales, histéresis, retención, invariancia a la ganancia), no su precisión en una
 * habitación real. Modelo de canal:
 *   - sala vacía: perfil de multitrayecto fijo A0[k] + ruido gaussiano (σ = 0,8) y una
 *     ganancia automática (AGC) que cambia en cada paquete (±5 %);
 *   - persona moviéndose: un reflector añade un rizado que se desplaza en frecuencia;
 *   - persona quieta: cambio estático del perfil + modulación de respiración (0,25 Hz).
 *
 * SPDX-License-Identifier: MIT
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "csi_presence.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int failures = 0;
static int checks = 0;
#define CHECK(cond, ...)                                       \
    do {                                                       \
        checks++;                                              \
        if (!(cond)) {                                         \
            failures++;                                        \
            printf("FALLO %s:%d: ", __FILE__, __LINE__);       \
            printf(__VA_ARGS__);                               \
            printf("\n");                                      \
        }                                                      \
    } while (0)

/* ───────────── Generador determinista ───────────── */

static unsigned long long rng = 0x9E3779B97F4A7C15ull;
static double uniform(void)
{
    rng = rng * 6364136223846793005ull + 1442695040888963407ull;
    return ((rng >> 11) + 0.5) / 9007199254740992.0;
}
static double gauss(void)
{
    double u1 = uniform(), u2 = uniform();
    return sqrt(-2 * log(u1)) * cos(2 * M_PI * u2);
}

enum scene { EMPTY, MOVING, STILL };
#define RATE 50.0

/** Amplitudes de un paquete (64 subportadoras, las de guarda a ~0) en el instante t (s). */
static void packet(enum scene sc, double t, float *amp)
{
    double gain = 1.0 + 0.05 * gauss();
    for (int k = 0; k < 64; k++) {
        bool guard = k == 0 || (k >= 27 && k <= 37);
        double a = guard ? 0.5 : 20 + 8 * sin(0.37 * k) + 5 * cos(0.91 * k);
        if (sc == MOVING) a += 6 * sin(2 * M_PI * (0.15 * k + 0.9 * t));
        if (sc == STILL) a += 3 * sin(0.53 * k + 1.1) + 0.3 * sin(2 * M_PI * 0.25 * t) * (k % 5 == 0);
        a = a * gain + 0.8 * gauss();
        amp[k] = (float)(a > 0 ? a : 0);
    }
}

typedef struct {
    int packets;
    int in_state[4];
    double first_ms[4]; /* primera vez en cada estado (ms desde el inicio del tramo), −1 = nunca */
} run_t;

static double clock_ms = 0;

static run_t run(csip_t *d, enum scene sc, double seconds)
{
    run_t r;
    memset(&r, 0, sizeof(r));
    for (int i = 0; i < 4; i++) r.first_ms[i] = -1;
    double t0 = clock_ms;
    int n = (int)(seconds * RATE);
    float amp[64];
    for (int i = 0; i < n; i++) {
        clock_ms += 1000.0 / RATE;
        packet(sc, clock_ms / 1000.0, amp);
        csip_result_t res = csip_process(d, amp, 64, (uint32_t)clock_ms);
        r.packets++;
        r.in_state[res.state]++;
        if (r.first_ms[res.state] < 0) r.first_ms[res.state] = clock_ms - t0;
    }
    return r;
}

/* ───────────── Pruebas unitarias ───────────── */

static void test_amplitudes(void)
{
    /* El ESP32 guarda cada subportadora como (imaginaria, real). */
    int8_t buf[] = {4, 3, -6, 8, 0, 0};
    float amp[3];
    int n = csip_amplitudes(buf, sizeof(buf), amp, 3);
    CHECK(n == 3, "n = %d", n);
    CHECK(fabsf(amp[0] - 5) < 1e-6f && fabsf(amp[1] - 10) < 1e-6f && amp[2] == 0, "amplitudes %f %f %f", amp[0], amp[1], amp[2]);
    CHECK(csip_amplitudes(buf, sizeof(buf), amp, 2) == 2, "respeta max_sc");
}

static void test_mask_and_init(void)
{
    csip_config_t cfg;
    csip_t d;
    csip_default_config(&cfg);
    CHECK(csip_init(&d, &cfg, NULL, 64) == 0, "init por defecto");
    CHECK(d.n_sel == 52, "52 subportadoras útiles en el L-LTF de 20 MHz (n = %d)", d.n_sel);
    CHECK(d.sel[0] == 1 && d.sel[25] == 26 && d.sel[26] == 38 && d.sel[51] == 63, "índices de la máscara");
    CHECK(d.state == CSIP_STATE_CALIBRATING, "empieza sin calibrar");
    csip_config_t bad = cfg;
    bad.motion_window = 1000;
    CHECK(csip_init(&d, &bad, NULL, 64) == -1, "rechaza una ventana demasiado grande");
    bad = cfg;
    bad.hampel_half = 9;
    CHECK(csip_init(&d, &bad, NULL, 64) == -1, "rechaza una ventana de Hampel demasiado grande");
}

static void test_turbulence_gain_invariant(void)
{
    float a[64], b[64];
    uint8_t sel[52];
    int n = 0;
    for (int k = 0; k < 64; k++) {
        a[k] = (float)(10 + 3 * sin(k * 0.4));
        b[k] = 3.7f * a[k];
        if ((k >= 1 && k <= 26) || (k >= 38 && k <= 63)) sel[n++] = (uint8_t)k;
    }
    float ta = csip_turbulence(a, sel, (uint8_t)n), tb = csip_turbulence(b, sel, (uint8_t)n);
    CHECK(ta > 0.05f && fabsf(ta - tb) < 1e-5f, "turbulencia invariante a la ganancia (%f, %f)", ta, tb);
}

static void test_hampel(void)
{
    float w[7] = {1.0f, 1.1f, 0.9f, 1.05f, 0.95f, 1.0f, 9.0f};
    float y = csip_hampel(w, 7, 9.0f, 3.0f);
    CHECK(fabsf(y - 1.0f) < 0.06f, "el pico se sustituye por la mediana (%f)", y);
    float w2[7] = {1.0f, 1.1f, 0.9f, 1.05f, 0.95f, 1.0f, 1.08f};
    CHECK(csip_hampel(w2, 7, 1.08f, 3.0f) == 1.08f, "un valor normal no cambia");
}

/* ───────────── Escenario completo ───────────── */

static void test_scenario(void)
{
    csip_config_t cfg;
    csip_t d;
    csip_default_config(&cfg);
    csip_init(&d, &cfg, NULL, 64);
    csip_start_calibration(&d, 20 * (uint32_t)RATE);

    run_t cal = run(&d, EMPTY, 20);
    CHECK(d.calibrated && d.state == CSIP_STATE_EMPTY, "termina la calibración en vacío");
    const csip_calibration_t *c = csip_calibration(&d);
    CHECK(c && c->motion_threshold > c->motion_mean && c->presence_threshold >= cfg.presence_floor, "umbrales por encima de la media en vacío");
    printf("  calibración: movimiento %.3g ± %.3g → umbral %.3g; presencia %.4f ± %.4f → umbral %.4f\n", c->motion_mean, c->motion_std, c->motion_threshold,
           c->presence_mean, c->presence_std, c->presence_threshold);
    (void)cal;

    run_t empty = run(&d, EMPTY, 120);
    CHECK(empty.in_state[CSIP_STATE_EMPTY] == empty.packets, "2 min de sala vacía sin falsas detecciones (%d de %d en vacío)",
          empty.in_state[CSIP_STATE_EMPTY], empty.packets);

    run_t moving = run(&d, MOVING, 10);
    CHECK(moving.first_ms[CSIP_STATE_MOTION] >= 0 && moving.first_ms[CSIP_STATE_MOTION] <= 1500,
          "movimiento detectado en ≤ 1,5 s (%.0f ms)", moving.first_ms[CSIP_STATE_MOTION]);
    printf("  movimiento detectado a los %.0f ms\n", moving.first_ms[CSIP_STATE_MOTION]);

    run_t still = run(&d, STILL, 30);
    int detected = still.in_state[CSIP_STATE_PRESENCE] + still.in_state[CSIP_STATE_MOTION];
    CHECK(still.in_state[CSIP_STATE_EMPTY] == 0, "persona quieta: nunca 'vacío' (%d paquetes en vacío)", still.in_state[CSIP_STATE_EMPTY]);
    CHECK(still.in_state[CSIP_STATE_PRESENCE] > still.packets / 2, "persona quieta: mayoría en 'presencia' (%d de %d)",
          still.in_state[CSIP_STATE_PRESENCE], still.packets);
    (void)detected;

    run_t leave = run(&d, EMPTY, 30);
    CHECK(leave.first_ms[CSIP_STATE_EMPTY] >= cfg.hold_ms, "se mantiene la presencia al menos hold_ms (vuelve a vacío a los %.0f ms)",
          leave.first_ms[CSIP_STATE_EMPTY]);
    CHECK(leave.first_ms[CSIP_STATE_EMPTY] >= 0 && leave.first_ms[CSIP_STATE_EMPTY] <= 20000, "vuelve a 'vacío' en ≤ 20 s (%.0f ms)",
          leave.first_ms[CSIP_STATE_EMPTY]);
    printf("  sala vacía otra vez a los %.0f ms de salir\n", leave.first_ms[CSIP_STATE_EMPTY]);

    /* La calibración guardada se puede recargar en otro detector. */
    csip_calibration_t saved = *csip_calibration(&d);
    csip_t d2;
    csip_init(&d2, &cfg, NULL, 64);
    CHECK(csip_load_calibration(&d2, &saved) == 0 && d2.state == CSIP_STATE_EMPTY, "carga una calibración guardada");
    saved.version = 99;
    CHECK(csip_load_calibration(&d2, &saved) == -1, "rechaza una calibración de otra versión");
}

int main(void)
{
    printf("csi_presence: pruebas con señales sintéticas\n");
    test_amplitudes();
    test_mask_and_init();
    test_turbulence_gain_invariant();
    test_hampel();
    test_scenario();
    printf("%d comprobaciones, %d fallos\n", checks, failures);
    return failures ? 1 : 0;
}
