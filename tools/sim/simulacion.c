/*
 * Ejecuta el detector real (csi_presence) sobre el modelo de canal SINTÉTICO de las pruebas y
 * escribe los resultados en CSV por la salida estándar, para dibujarlos con tools/sim/figura.py.
 *
 *   A,<t_s>,<a0>,...,<a63>                     amplitudes de cada paquete
 *   R,<t_s>,<estado>,<mov>,<umbral_mov>,<pres>,<umbral_pres>   cada evaluación
 *   F,<t_s>,<escena>                            cambio de escena
 *
 * Escenario: 20 s de calibración (vacío), 20 s vacío, 12 s caminando, 25 s quieto, 25 s vacío.
 *
 * SPDX-License-Identifier: MIT
 */
#include <math.h>
#include <stdio.h>

#include "csi_presence.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static unsigned long long rng = 0x9E3779B97F4A7C15ull;
static double uniform(void)
{
    rng = rng * 6364136223846793005ull + 1442695040888963407ull;
    return ((rng >> 11) + 0.5) / 9007199254740992.0;
}
static double gauss(void)
{
    return sqrt(-2 * log(uniform())) * cos(2 * M_PI * uniform());
}

enum scene { EMPTY, MOVING, STILL };
static const char *NAMES[] = {"vacio", "caminando", "quieto"};

static void packet(enum scene sc, double t, float *amp)
{
    double gain = 1.0 + 0.05 * gauss();
    for (int k = 0; k < 64; k++) {
        int guard = k == 0 || (k >= 27 && k <= 37);
        double a = guard ? 0.5 : 20 + 8 * sin(0.37 * k) + 5 * cos(0.91 * k);
        if (sc == MOVING) a += 6 * sin(2 * M_PI * (0.15 * k + 0.9 * t));
        if (sc == STILL) a += 3 * sin(0.53 * k + 1.1) + 0.3 * sin(2 * M_PI * 0.25 * t) * (k % 5 == 0);
        a = a * gain + 0.8 * gauss();
        amp[k] = (float)(a > 0 ? a : 0);
    }
}

int main(void)
{
    csip_config_t cfg;
    csip_t d;
    csip_default_config(&cfg);
    csip_init(&d, &cfg, NULL, 64);
    csip_start_calibration(&d, 20 * 50);
    const struct { enum scene s; double secs; } plan[] = {{EMPTY, 20}, {EMPTY, 20}, {MOVING, 12}, {STILL, 25}, {EMPTY, 25}};
    double t = 0;
    float amp[64];
    for (unsigned p = 0; p < sizeof(plan) / sizeof(plan[0]); p++) {
        printf("F,%.2f,%s\n", t, p == 0 ? "calibracion" : NAMES[plan[p].s]);
        int n = (int)(plan[p].secs * 50);
        for (int i = 0; i < n; i++) {
            t += 0.02;
            packet(plan[p].s, t, amp);
            csip_result_t r = csip_process(&d, amp, 64, (uint32_t)(t * 1000));
            printf("A,%.2f", t);
            for (int k = 0; k < 64; k++) printf(",%.1f", amp[k]);
            printf("\n");
            if (r.evaluated)
                printf("R,%.2f,%s,%g,%g,%g,%g\n", t, csip_state_name(r.state), r.motion_score, r.motion_threshold, r.presence_score,
                       r.presence_threshold);
        }
    }
    return 0;
}
