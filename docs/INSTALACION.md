# Instalación, montaje y puesta en marcha

## Material

| Elemento | Notas |
|---|---|
| ESP32, ESP32-S3 o ESP32-C3 | Con antena externa (conector IPEX) es más estable que con la de PCB |
| Router Wi-Fi de 2,4 GHz | El de casa vale; la placa se conecta como un cliente más |
| Cable USB | Para grabar y para ver la salida serie |
| (Opcional) broker MQTT y Home Assistant | Para integrarlo en domótica |

El ESP32-C6 y el C5 tienen otra estructura de configuración del CSI y todavía no están soportados.

## Dónde colocarlo

La zona sensible es, sobre todo, el volumen entre el router y la placa: lo que corta o refleja
esos caminos. Recomendaciones:

- **Distancia:** separe la placa del router entre 3 y 8 m, con la zona a vigilar en medio o cerca de la línea entre ambos.
- **Altura:** de 0,8 a 1,5 m (la altura del torso).
- **Entorno:** lejos de ventiladores, cortinas que se muevan y aparatos que vibren, porque también cambian el canal.
- **Cobertura:** una placa por habitación. Las paredes atenúan y la detección se vuelve poco fiable de una sala a otra.

## Compilar y grabar

Requiere [ESP-IDF v5.4](https://docs.espressif.com/projects/esp-idf/en/v5.4/esp32/get-started/)
(v5.3 o posterior).

```bash
git clone https://github.com/rcesarvillalobosp-sys/esp32-wifi-presence.git
cd esp32-wifi-presence
idf.py set-target esp32          # o esp32s3 / esp32c3
idf.py menuconfig                # "Detección de presencia por Wi-Fi" → SSID y contraseña
idf.py build flash monitor
```

En cada ejecución de la CI hay binarios ya compilados para cada chip (pestaña **Actions** →
artefactos `firmware-<chip>`). Se pueden grabar con `esptool.py` usando `flasher_args.json`, pero
el SSID se configura en la compilación, así que lo normal es compilar.

## Configuración (menuconfig)

| Opción | Por defecto | Para qué |
|---|---|---|
| SSID / contraseña | — | Red a la que se conecta |
| Paquetes por segundo | 50 | Ritmo del ping al router (CSI por segundo) |
| Duración de la calibración | 30 s | Tiempo con la sala vacía |
| Sensibilidad de movimiento k ×10 | 40 | Umbral = media + k·σ; menos = más sensible |
| Sensibilidad de presencia k ×10 | 50 | Ídem para la presencia estática |
| Retención | 5 s | Tiempo en "presencia" tras la última detección |
| Volcar CSI crudo | no | Para registrar datos con `tools/csi_record.py` |
| GPIO del LED / botón | 2 / 0 | −1 para desactivarlos |
| MQTT, URI, usuario, prefijo | desactivado | Publicación y Home Assistant |

## Primer arranque: calibración

1. Al arrancar sin calibración guardada, la placa espera 10 s (cuenta atrás en la salida serie) y
   calibra durante 30 s. **La habitación debe estar vacía y quieta.** El LED parpadea rápido.
2. Al terminar, guarda la calibración en NVS y muestra los umbrales:

   ```
   I (41234) presencia: calibración terminada: umbral movimiento 5.01e-05, presencia 0.0150
   ```

3. Para recalibrar (si cambia la disposición de los muebles, se mueve el router…), mantenga 3 s
   el botón BOOT o publique `calibrar` en `<prefijo>/cmd`.

## Comprobar que funciona

```bash
pip install -r tools/requirements.txt
python tools/csi_monitor.py --port COM5        # o /dev/ttyUSB0
```

El monitor dibuja las dos puntuaciones con sus umbrales y colorea el estado. Esto es lo que
debería verse:

| Prueba | Qué debería verse |
|---|---|
| Sala vacía 2 minutos | Ambas puntuaciones por debajo de su umbral; estado `vacio` |
| Caminar por la sala | La puntuación de movimiento sube por encima del umbral en ≈ 1 s; `movimiento` |
| Sentarse quieto | La de presencia queda por encima de su umbral; `presencia` |
| Salir | Tras la retención (5 s) y unos segundos de media móvil, `vacio` |

Si salta en vacío, suba *k* o recalibre en mejores condiciones. Si no detecta a una persona
quieta, baje *k* de presencia o acerque la zona a la línea router–placa.

## Simular el detector sin hardware

`tools/sim/simulacion.c` ejecuta el detector real sobre el modelo de canal sintético de las
pruebas y `tools/sim/figura.py` dibuja el resultado (la figura del README):

```bash
cc -O2 -std=c99 -Icomponents/csi_presence/include components/csi_presence/csi_presence.c \
   tools/sim/simulacion.c -lm -o simulacion
./simulacion > sim.csv
python tools/sim/figura.py sim.csv simulacion.png
```

## Registrar datos para analizarlos

Con `CONFIG_PRESENCE_RAW_CSI=y`:

```bash
python tools/csi_record.py --port COM5 --etiqueta vacio --segundos 60 datos/vacio.csv
python tools/csi_record.py --port COM5 --etiqueta caminando --segundos 60 datos/caminando.csv
python tools/csi_plot.py datos/caminando.csv --png caminando.png
```
