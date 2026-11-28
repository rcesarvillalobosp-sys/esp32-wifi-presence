"""Pruebas del lector de la salida serie (sin hardware): python -m pytest tools"""
from presence_protocol import CsiFrame, Status, parse_line

LINEA = ('{"t":12345,"estado":"presencia","mov":1.2e-05,"umbral_mov":5e-05,"pres":0.021,'
         '"umbral_pres":0.015,"rssi":-48,"pps":49.6,"perdidos":0,"cal":1.00,"wifi":true}')


def test_estado():
    s = parse_line(LINEA + "\r\n")
    assert isinstance(s, Status)
    assert s.estado == "presencia" and s.detectado
    assert s.rssi == -48 and abs(s.pres - 0.021) < 1e-9 and s.wifi


def test_csi():
    f = parse_line("CSI,100,-50," + ",".join(["1.5"] * 64))
    assert isinstance(f, CsiFrame)
    assert f.t_ms == 100 and f.rssi == -50 and len(f.amplitudes) == 64 and f.amplitudes[0] == 1.5


def test_ignora_otras_lineas():
    assert parse_line("I (523) wifi_csi: conectado") is None
    assert parse_line('{"estado":"desconocido"}') is None
    assert parse_line('{"estado":"vacio", roto') is None
    assert parse_line("CSI,x,1,2") is None
