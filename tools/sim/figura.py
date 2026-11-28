"""Dibuja la salida de simulacion.c (detector real sobre un canal sintético).

Uso:
    ./simulacion > sim.csv && python tools/sim/figura.py sim.csv docs/img/simulacion.png
"""
from __future__ import annotations

import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402

UTILES = [k for k in range(64) if 2 <= k <= 26 or 38 <= k <= 63]
COLOR_ESTADO = {"calibrando": "#d9d9d9", "vacio": "#ffffff", "presencia": "#ffe3a3", "movimiento": "#ffb4a6"}


def main(entrada: str, salida: str) -> None:
    amps, res, fases = [], [], []
    for linea in open(entrada, encoding="utf-8"):
        p = linea.strip().split(",")
        if p[0] == "A":
            amps.append([float(p[1])] + [float(x) for x in p[2:]])
        elif p[0] == "R":
            res.append((float(p[1]), p[2], *map(float, p[3:7])))
        elif p[0] == "F":
            fases.append((float(p[1]), p[2]))
    a = np.array(amps)
    t0 = fases[1][0]  # se omite la calibración en la figura
    a = a[a[:, 0] >= t0]
    t = a[:, 0] - t0
    res = [r for r in res if r[0] >= t0]
    tr = np.array([r[0] - t0 for r in res])

    plt.rcParams.update({"font.size": 10, "axes.edgecolor": "#c9d2d6", "axes.titleweight": "normal"})
    fig = plt.figure(figsize=(12.8, 8.0), dpi=100, facecolor="#f6f8f9")
    gs = fig.add_gridspec(3, 1, height_ratios=[1.3, 1, 1], hspace=0.12, left=0.075, right=0.975, top=0.9, bottom=0.08)
    fig.suptitle("Detección de presencia por Wi-Fi (CSI): amplitud por subportadora, puntuaciones y estado",
                 x=0.075, ha="left", fontsize=14, color="#1b2a33")
    fig.text(0.075, 0.915, "Detector real (csi_presence) sobre un modelo de canal SINTÉTICO — no son medidas de campo",
             fontsize=9.5, color="#8a4b0f")

    ax0 = fig.add_subplot(gs[0])
    ax0.imshow(a[:, 1:][:, UTILES].T, aspect="auto", origin="lower", extent=[t[0], t[-1], 0, len(UTILES)], cmap="viridis")
    ax0.set_ylabel("subportadora")
    ax0.tick_params(labelbottom=False)

    def sombrear(ax):
        for i in range(len(res) - 1):
            ax.axvspan(tr[i], tr[i + 1], color=COLOR_ESTADO[res[i][1]], lw=0, zorder=0)
        for ft, nombre in fases[1:]:
            ax.axvline(ft - t0, color="#5b666b", lw=0.8, ls=":")

    ax1 = fig.add_subplot(gs[1], sharex=ax0)
    sombrear(ax1)
    ax1.semilogy(tr, [r[2] for r in res], color="#0e7c86", lw=1.6, label="movimiento (varianza de la turbulencia)")
    ax1.semilogy(tr, [r[3] for r in res], color="#c0392b", ls="--", lw=1, label="umbral")
    ax1.legend(loc="upper left", fontsize=8.5, framealpha=0.9)
    ax1.tick_params(labelbottom=False)

    ax2 = fig.add_subplot(gs[2], sharex=ax0)
    sombrear(ax2)
    ax2.plot(tr, [r[4] * 100 for r in res], color="#d9822b", lw=1.6, label="presencia (cambio del perfil, %)")
    ax2.plot(tr, [r[5] * 100 for r in res], color="#c0392b", ls="--", lw=1, label="umbral")
    ax2.legend(loc="upper left", fontsize=8.5, framealpha=0.9)
    ax2.set_xlabel("segundos")

    for ft, nombre in fases[1:]:
        ax0.text(ft - t0 + 0.4, len(UTILES) - 4, nombre, color="white", fontsize=10, weight="bold")
    from matplotlib.patches import Patch

    fig.legend(handles=[Patch(color=COLOR_ESTADO[k], label=f"estado: {k}") for k in ("vacio", "presencia", "movimiento")],
               loc="lower right", ncol=3, fontsize=8.5, frameon=False, bbox_to_anchor=(0.975, 0.005))
    fig.savefig(salida, facecolor=fig.get_facecolor())
    print(f"figura guardada en {salida}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
