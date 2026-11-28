# Protocolos: consola USB, MQTT y Home Assistant

## Serie

115200 baudios por el puerto USB de la placa (UART0, o el USB-Serial-JTAG si la consola está
ahí). Una línea de estado por segundo:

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
`tools/presence_protocol.py` interpreta los dos formatos. A 50 paquetes/s el volcado crudo no
cabe en 115200 baudios: súbalos a 921600 en menuconfig.

### Órdenes de texto

Por el mismo puerto se pueden escribir órdenes terminadas en salto de línea (las usa el
[panel web](https://rcesarvillalobosp-sys.github.io/esp32-wifi-presence/) y sirven desde cualquier monitor serie):

| Orden | Qué hace |
|---|---|
| `calibrar` | Recalibra tras 10 s de cuenta atrás (sala vacía). Sin conexión al router queda pendiente. |
| `info` | Responde `{"info":{"firmware","version","chip","ssid","ip","wifi"}}` |
| `olvidar-wifi` | Borra la red guardada en NVS y reinicia; la placa vuelve a esperar al instalador |
| `reiniciar` | Reinicia la placa |

### Improv Wi-Fi Serial

El firmware implementa [Improv Wi-Fi Serial](https://www.improv-wifi.com/serial/) en el mismo
puerto (`components/improv_serial` y `main/console.c`). Es lo que usa ESP Web Tools para pedir la
red justo después de grabar.

Trama: `"IMPROV"`, versión `1`, tipo, longitud, datos y suma (todos los bytes anteriores módulo
256). Las tramas de la placa terminan además en `
`.

| Orden RPC | Respuesta de la placa |
|---|---|
| `0x01` enviar Wi-Fi (SSID, contraseña) | error `0x00`, estado `0x03` (conectando); si conecta en 20 s: estado `0x04` y resultado vacío (no hay página web en la placa); si no: error `0x03` y estado `0x02` |
| `0x02` estado actual | `0x04` y resultado vacío si está conectada; si no, `0x02` |
| `0x03` información | `esp32-wifi-presence`, versión, chip (`esp32`, `esp32s3`, `esp32c3`), `Presencia Wi-Fi` |
| `0x04` buscar redes | Un resultado por red (SSID, RSSI, `YES`/`NO` si pide clave) y uno vacío al final |
| otra | error `0x02` (orden desconocida) |

La red recibida se guarda en NVS y tiene prioridad sobre la de menuconfig. Si la nueva red no
conecta, la placa vuelve a la anterior.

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
