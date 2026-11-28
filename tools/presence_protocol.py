"""Lectura de la salida serie del firmware esp32-wifi-presence.

El firmware escribe dos tipos de línea:

* Estado (una por segundo), JSON::

    {"t":12345,"estado":"presencia","mov":1.2e-05,"umbral_mov":5e-05,"pres":0.021,
     "umbral_pres":0.015,"rssi":-48,"pps":49.6,"perdidos":0,"cal":1.00,"wifi":true}

* CSI crudo (una por paquete, si CONFIG_PRESENCE_RAW_CSI)::

    CSI,<t_ms>,<rssi>,<a0>,<a1>,...,<a63>

El resto (registros del ESP-IDF, arranque) se ignora.
"""
from __future__ import annotations

import json
from dataclasses import dataclass
from typing import Optional, Union

ESTADOS = ("calibrando", "vacio", "presencia", "movimiento")


@dataclass(frozen=True)
class Status:
    """Línea de estado del detector."""

    t_ms: int
    estado: str
    mov: float
    umbral_mov: float
    pres: float
    umbral_pres: float
    rssi: int
    pps: float
    perdidos: int
    cal: float
    wifi: bool

    @property
    def detectado(self) -> bool:
        return self.estado in ("presencia", "movimiento")


@dataclass(frozen=True)
class CsiFrame:
    """Amplitudes de las subportadoras de un paquete."""

    t_ms: int
    rssi: int
    amplitudes: tuple[float, ...]


Line = Union[Status, CsiFrame]


def parse_line(line: str) -> Optional[Line]:
    """Interpreta una línea de la salida serie; None si no es de estado ni de CSI."""
    s = line.strip()
    if s.startswith("CSI,"):
        parts = s.split(",")
        if len(parts) < 4:
            return None
        try:
            return CsiFrame(int(parts[1]), int(parts[2]), tuple(float(x) for x in parts[3:]))
        except ValueError:
            return None
    if s.startswith("{") and '"estado"' in s:
        try:
            d = json.loads(s)
            if d.get("estado") not in ESTADOS:
                return None
            return Status(
                t_ms=int(d["t"]),
                estado=d["estado"],
                mov=float(d["mov"]),
                umbral_mov=float(d["umbral_mov"]),
                pres=float(d["pres"]),
                umbral_pres=float(d["umbral_pres"]),
                rssi=int(d["rssi"]),
                pps=float(d["pps"]),
                perdidos=int(d["perdidos"]),
                cal=float(d["cal"]),
                wifi=bool(d.get("wifi", True)),
            )
        except (ValueError, KeyError, TypeError):
            return None
    return None
