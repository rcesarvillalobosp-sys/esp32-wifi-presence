"""Registra la salida del sensor en CSV para analizarla después.

Necesita el firmware con CONFIG_PRESENCE_RAW_CSI=y (menuconfig → Algoritmo).

Uso:
    python tools/csi_record.py --port COM5 --etiqueta vacio --segundos 60 datos/vacio.csv

Escribe dos archivos: <salida> con el CSI de cada paquete (t_ms, rssi, a0..a63, etiqueta) y
<salida>.estado.csv con las líneas de estado del detector.
"""
from __future__ import annotations

import argparse
import csv
import sys
import time

import serial

from presence_protocol import CsiFrame, Status, parse_line


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("salida")
    ap.add_argument("--port", required=True)
    ap.add_argument("--baud", type=int, default=921600, help="el volcado crudo necesita la consola a 921600 (menuconfig)")
    ap.add_argument("--segundos", type=float, default=60)
    ap.add_argument("--etiqueta", default="", help="qué ocurre en la sala: vacio, quieto, caminando…")
    args = ap.parse_args()

    ser = serial.Serial(args.port, args.baud, timeout=0.2)
    n_csi = n_est = 0
    fin = time.monotonic() + args.segundos
    with open(args.salida, "w", newline="") as f_csi, open(args.salida + ".estado.csv", "w", newline="") as f_est:
        w_csi = csv.writer(f_csi)
        w_est = csv.writer(f_est)
        w_csi.writerow(["t_ms", "rssi"] + [f"a{k}" for k in range(64)] + ["etiqueta"])
        w_est.writerow(["t_ms", "estado", "mov", "umbral_mov", "pres", "umbral_pres", "rssi", "pps", "etiqueta"])
        while time.monotonic() < fin:
            item = parse_line(ser.readline().decode(errors="replace"))
            if isinstance(item, CsiFrame):
                w_csi.writerow([item.t_ms, item.rssi, *item.amplitudes, args.etiqueta])
                n_csi += 1
            elif isinstance(item, Status):
                w_est.writerow([item.t_ms, item.estado, item.mov, item.umbral_mov, item.pres, item.umbral_pres,
                                item.rssi, item.pps, args.etiqueta])
                n_est += 1
    print(f"{n_csi} paquetes de CSI y {n_est} líneas de estado guardados en {args.salida}")
    if n_csi == 0:
        print("Aviso: no llegó CSI crudo. Active CONFIG_PRESENCE_RAW_CSI en menuconfig.", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
