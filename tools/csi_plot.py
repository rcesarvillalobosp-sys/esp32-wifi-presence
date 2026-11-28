"""Gráficas de un registro hecho con csi_record.py.

Uso:
    python tools/csi_plot.py datos/caminando.csv [--png salida.png]

Muestra el mapa de amplitudes (subportadora × tiempo) y la turbulencia por paquete
(coeficiente de variación entre subportadoras), la misma magnitud que usa el detector.
"""
from __future__ import annotations

import argparse
import sys

import matplotlib.pyplot as plt
import numpy as np

# Subportadoras útiles del L-LTF de 20 MHz (igual que el firmware: 2–26 y 38–63).
UTILES = [k for k in range(64) if 2 <= k <= 26 or 38 <= k <= 63]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("csv")
    ap.add_argument("--png", help="guardar la figura en lugar de mostrarla")
    args = ap.parse_args()

    datos = np.genfromtxt(args.csv, delimiter=",", skip_header=1, usecols=range(66))
    if datos.ndim == 1:
        datos = datos[None, :]
    t = (datos[:, 0] - datos[0, 0]) / 1000.0
    amp = datos[:, 2:66][:, UTILES]
    turb = amp.std(axis=1) / np.maximum(amp.mean(axis=1), 1e-9)

    fig, (ax1, ax2) = plt.subplots(2, 1, sharex=True, figsize=(11, 6), gridspec_kw={"height_ratios": [2, 1]})
    im = ax1.imshow(amp.T, aspect="auto", origin="lower", extent=[t[0], t[-1], 0, len(UTILES)], cmap="viridis")
    ax1.set_ylabel("subportadora útil")
    ax1.set_title("Amplitud del CSI", loc="left")
    fig.colorbar(im, ax=ax1, label="amplitud")
    ax2.plot(t, turb, lw=0.8, color="#1f4e79")
    ax2.set_ylabel("turbulencia (σ/μ)")
    ax2.set_xlabel("segundos")
    plt.tight_layout()
    if args.png:
        fig.savefig(args.png, dpi=150)
        print(f"Figura guardada en {args.png}")
    else:
        plt.show()
    return 0


if __name__ == "__main__":
    sys.exit(main())
