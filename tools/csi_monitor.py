"""Monitor en vivo del sensor: puntuaciones, umbrales y estado.

Uso:
    python tools/csi_monitor.py --port COM5            (Windows)
    python tools/csi_monitor.py --port /dev/ttyUSB0    (Linux)

Dibuja las dos puntuaciones con sus umbrales y colorea el fondo según el estado.
"""
from __future__ import annotations

import argparse
import collections
import sys

import matplotlib.pyplot as plt
import serial
from matplotlib.animation import FuncAnimation

from presence_protocol import Status, parse_line

COLORES = {"calibrando": "#c9c9c9", "vacio": "#ffffff", "presencia": "#ffe9a8", "movimiento": "#ffb3a7"}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, default=921600)
    ap.add_argument("--ventana", type=int, default=120, help="segundos visibles")
    args = ap.parse_args()

    ser = serial.Serial(args.port, args.baud, timeout=0.05)
    hist: collections.deque[Status] = collections.deque(maxlen=args.ventana)

    fig, (ax_m, ax_p) = plt.subplots(2, 1, sharex=True, figsize=(10, 6))
    fig.canvas.manager.set_window_title("esp32-wifi-presence")

    def update(_frame):
        while ser.in_waiting:
            item = parse_line(ser.readline().decode(errors="replace"))
            if isinstance(item, Status):
                hist.append(item)
                print(f"{item.estado:11s} mov={item.mov:.3g}/{item.umbral_mov:.3g} "
                      f"pres={item.pres:.4f}/{item.umbral_pres:.4f} rssi={item.rssi} pps={item.pps:.0f}")
        if not hist:
            return
        t = [(s.t_ms - hist[-1].t_ms) / 1000 for s in hist]
        for ax, val, thr, titulo in ((ax_m, "mov", "umbral_mov", "Movimiento (varianza de la turbulencia)"),
                                     (ax_p, "pres", "umbral_pres", "Presencia (cambio del perfil)")):
            ax.clear()
            for i in range(len(hist) - 1):
                ax.axvspan(t[i], t[i + 1], color=COLORES[hist[i].estado], lw=0)
            ax.plot(t, [getattr(s, val) for s in hist], color="#1f4e79", lw=1.6)
            ax.plot(t, [getattr(s, thr) for s in hist], color="#c0392b", ls="--", lw=1, label="umbral")
            ax.set_title(titulo, loc="left", fontsize=10)
            ax.legend(loc="upper left", fontsize=8)
        ax_p.set_xlabel("segundos")
        ax_m.set_title(f"Estado: {hist[-1].estado}   RSSI {hist[-1].rssi} dBm   {hist[-1].pps:.0f} paquetes/s",
                       loc="right", fontsize=10)

    _anim = FuncAnimation(fig, update, interval=200, cache_frame_data=False)
    plt.tight_layout()
    plt.show()
    return 0


if __name__ == "__main__":
    sys.exit(main())
