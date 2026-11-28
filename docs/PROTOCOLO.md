# Salidas: serie, MQTT y Home Assistant

## Serie

921600 baudios (configurable en `sdkconfig.defaults`). Una línea de estado por segundo:

```json
{"t":12345,"estado":"presencia","mov":1.2e-05,"umbral_mov":5e-05,"pres":0.021,"umbral_pres":0.015,"rssi":-48,"pps":49.6,"perdidos":0,"cal":1.00,"wifi":true}
```

| Campo | Significado |
|---|---|
| `t` | Milisegundos desde el arranque |
| `estado` | `calibrando`, `vacio`, `presencia` o `movimiento` |
| `mov`, `umbral_mov` | Puntuación de movimiento (varianza de la turbulencia) y su umbral |
| `pres`, `umbral_pres` | Puntuación de presencia (cambio relativo del perfil) y su umbral |
| `rssi` | RSSI del último paquete del router (dBm) |
| `pps` | Paquetes de CSI por segundo recibidos (debería rondar los 50) |
| `perdidos` | Paquetes descartados por cola llena (acumulado) |
| `cal` | Progreso de la calibración (1,00 = calibrado) |
| `wifi` | Conectado al router |

Con `CONFIG_PRESENCE_RAW_CSI=y`, además, una línea por paquete:

```
CSI,<t_ms>,<rssi>,<a0>,<a1>,…,<a63>
```

`a0`…`a63` son las amplitudes, en el orden del búfer del ESP32: 0…31 y después −32…−1.
`tools/presence_protocol.py` interpreta los dos formatos.

## MQTT

Se activa en menuconfig. `<p>` es el prefijo (por defecto `presencia/sala`).

| Tema | Dirección | Contenido | Retenido |
|---|---|---|---|
| `<p>/estado` | publica | `vacio`, `presencia`, `movimiento`, `calibrando` | sí |
| `<p>/metricas` | publica | la línea JSON de estado, cada 2 s | no |
| `<p>/disponible` | publica | `online`; `offline` como último mensaje (LWT) | sí |
| `<p>/cmd` | escucha | `calibrar`: recalibra tras 10 s (sala vacía) | — |

El identificador del cliente es `wifipres_<3 últimos bytes de la MAC>`.

## Home Assistant

Con el descubrimiento activado, el sensor aparece solo, como el dispositivo "Sensor Wi-Fi de
presencia", con dos sensores binarios:

| Entidad | Clase | ON cuando |
|---|---|---|
| Presencia | `occupancy` | `presencia` o `movimiento` |
| Movimiento | `motion` | `movimiento` |

La disponibilidad sigue al tema `<p>/disponible`. Ejemplo de automatización:

```yaml
automation:
  - alias: Apagar la luz si la sala lleva 10 minutos vacía
    trigger:
      - platform: state
        entity_id: binary_sensor.sensor_wi_fi_de_presencia_presencia
        to: "off"
        for: "00:10:00"
    action:
      - service: light.turn_off
        target:
          entity_id: light.sala
```
