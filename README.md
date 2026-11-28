# Detección de presencia por Wi-Fi con ESP32

[![CI](https://github.com/rcesarvillalobosp-sys/esp32-wifi-presence/actions/workflows/ci.yml/badge.svg)](https://github.com/rcesarvillalobosp-sys/esp32-wifi-presence/actions/workflows/ci.yml)
![ESP-IDF v5.4](https://img.shields.io/badge/ESP--IDF-v5.4-red)
![Chips](https://img.shields.io/badge/chips-ESP32%20%7C%20S3%20%7C%20C3-blue)
![Licencia MIT](https://img.shields.io/badge/licencia-MIT-green)

Un ESP32 detecta si hay **personas en una habitación, quietas o en movimiento**, usando solo la
señal Wi-Fi de un router normal: sin cámaras, sin micrófonos y sin sensores PIR. Mide el **CSI
(Channel State Information)**, es decir, cómo llega cada una de las subportadoras de la señal. El
cuerpo humano altera los caminos por los que viaja la señal, y ese cambio se puede medir.

```
   router Wi-Fi  ── 50 respuestas al ping por segundo ──▶  ESP32
        ▲                                                   │  CSI de 51 subportadoras
        └───────── persona en medio: cambia el multitrayecto┘
                                                            ▼
                     vacío · presencia · movimiento  →  serie · LED · MQTT · Home Assistant
```

![Detector sobre un canal sintético](docs/img/simulacion.png)

*El detector real (`csi_presence`) sobre el **modelo de canal sintético** de las pruebas. No son
medidas de campo. Al caminar, el perfil de amplitudes ondula y la varianza de la turbulencia
supera su umbral. Con la persona quieta, el perfil queda desplazado y la puntuación de presencia
se mantiene alta. Al salir, la retención y la media de 3 s devuelven el estado a vacío. Se
reproduce con `tools/sim/` (ver [docs/INSTALACION.md](docs/INSTALACION.md)).*

## Qué hace

- **Dos indicadores complementarios:**
  - **Movimiento:** varianza en 1 s de la "turbulencia" (σ/μ de las amplitudes entre subportadoras), con un filtro de Hampel. No le afecta la ganancia automática del receptor.
  - **Presencia estática:** cuánto se aparta el perfil de amplitudes (media de 3 s) del de la sala vacía. Detecta a una persona sentada o de pie que apenas se mueve.
- **Calibración en sala vacía:** umbrales = media + k·σ de cada indicador. Se guarda en la memoria flash y se puede repetir con el botón o por MQTT.
- **Decisión robusta:** histéresis (2 evaluaciones para activar y 5 para desactivar), retención de la presencia (5 s) y adaptación lenta a la deriva del entorno mientras la sala está vacía.
- **Instalación desde el navegador:** ESP Web Tools graba el firmware y la red Wi-Fi se envía por Improv Wi-Fi Serial; se guarda en la flash, sin recompilar.
- **Salidas:** línea JSON por el puerto serie cada segundo (con órdenes de vuelta: `calibrar`, `info`…), LED de estado y **MQTT con descubrimiento automático en Home Assistant** (sensores `occupancy` y `motion`).
- **Herramientas de Python:** monitor en vivo, registro de datos en CSV y gráficas de amplitud por subportadora.
- **Algoritmo portable y probado:** C99 sin memoria dinámica, con pruebas en el ordenador y CI que compila el firmware para ESP32, ESP32-S3 y ESP32-C3.

## Probarlo sin hardware

En el **[ESP32 Virtual Lab](https://esp32-virtual-lab.rcesarvillalobosp.workers.dev/?ejemplo=presencia)**
este mismo algoritmo (`csi_presence`, sin cambios) corre en un ESP32 simulado. Se coloca a una
persona en la planta de la sala, quieta o caminando, y el canal sale de un modelo físico de
trazado de rayos. Sirve para entender el algoritmo y sus ajustes; la precisión real se mide con
hardware.

## Empezar sin instalar nada

Abre **[el instalador web](https://rcesarvillalobosp-sys.github.io/esp32-wifi-presence/)** en Chrome o Edge, conecta la placa por USB y pulsa
«Instalar en mi ESP32». El navegador graba el firmware adecuado para tu chip y, en el mismo
diálogo, te pide la red Wi-Fi (protocolo Improv). En esa página tienes también el **panel en
vivo**: estado, puntuaciones con sus umbrales y botón de recalibrar, leídos por USB.

Los binarios de cada versión están en [Releases](https://github.com/rcesarvillalobosp-sys/esp32-wifi-presence/releases).

## Compilar desde el código

```bash
git clone https://github.com/rcesarvillalobosp-sys/esp32-wifi-presence.git
cd esp32-wifi-presence
idf.py set-target esp32                 # o esp32s3 / esp32c3
idf.py menuconfig                       # opcional: SSID y clave (si no, por el instalador web)
idf.py build flash monitor
```

En el primer arranque, deje la habitación **vacía** durante la cuenta atrás y la calibración
(10 + 30 s). Después:

```bash
pip install -r tools/requirements.txt
python tools/csi_monitor.py --port COM5
```

Guía completa (material, colocación, configuración, pruebas):
[docs/INSTALACION.md](docs/INSTALACION.md).

## Documentación

| Documento | Contenido |
|---|---|
| [docs/TEORIA.md](docs/TEORIA.md) | Qué es el CSI, por qué cambia con una persona, fórmulas de los indicadores, calibración y decisión |
| [docs/INSTALACION.md](docs/INSTALACION.md) | Material, colocación, compilación, configuración, calibración y comprobación |
| [docs/ARQUITECTURA.md](docs/ARQUITECTURA.md) | Tareas, flujo de datos, módulos, decisiones de diseño y recursos |
| [docs/PROTOCOLO.md](docs/PROTOCOLO.md) | Salida serie, órdenes de la consola, Improv, temas MQTT y Home Assistant |
| [docs/Presentacion-Deteccion-WiFi.pdf](docs/Presentacion-Deteccion-WiFi.pdf) | Presentación del proyecto |

## Estructura

```
components/csi_presence/   algoritmo (C99 portable) — csi_presence.h documenta la API
components/improv_serial/  protocolo Improv Wi-Fi Serial (C99 portable) — improv.h
main/                      firmware ESP-IDF: Wi-Fi + CSI, detección, NVS, LED, botón, MQTT, consola
web/                       instalador (ESP Web Tools) y panel en vivo (Web Serial)
tests/                     pruebas del algoritmo en el ordenador (señales sintéticas)
tools/                     monitor, registro y gráficas (Python)
tools/sim/                 simulación del detector sobre el canal sintético y su figura
docs/                      teoría, instalación, arquitectura, protocolo y presentación
```

## Pruebas

```bash
cmake -S tests -B build-tests && cmake --build build-tests && ctest --test-dir build-tests -V
python -m pytest tools
```

`tests/` incluye también las pruebas del protocolo Improv (tramas, sumas, órdenes mal formadas).

Las pruebas del algoritmo usan un **modelo sintético de canal**:
- sala vacía con ruido y AGC variable;
- persona en movimiento como un reflector que se desplaza;
- persona quieta como un cambio estático del perfil con respiración.

Comprueban la lógica:
- calibración y recarga de la calibración guardada;
- 2 minutos sin falsas alarmas en vacío;
- movimiento detectado en menos de 1,5 s;
- persona quieta nunca marcada como vacío;
- retención de la presencia e invariancia a la ganancia.

**No miden la precisión en una habitación real**: eso depende del lugar y hay que medirlo con el
hardware (ver más abajo).

## Estado y limitaciones

- **Estado de la verificación:** el algoritmo está probado y el firmware compila en la CI para tres chips. **Falta la validación en campo con hardware real**: precisión, tasa de falsas alarmas y alcance en distintas habitaciones. Los umbrales por defecto (k, mínimos) son un punto de partida razonable y deben ajustarse con `tools/csi_monitor.py`.
- **Qué no hace:** detecta presencia y movimiento, pero **no cuenta personas ni las identifica**, y no sustituye a un sistema de seguridad certificado.
- **Una sala por placa:** la sensibilidad se concentra entre el router y la placa.
- **Interferencias:** ventiladores, cortinas, mascotas y otras fuentes de movimiento también cambian el canal.
- **Chips:** ESP32-C6 y C5 (otra estructura de CSI) no están soportados todavía.
- **Privacidad:** saber cuándo hay alguien en casa es un dato sensible. El firmware no envía nada fuera de su red local; si usa MQTT, proteja el broker.

## Créditos y referencias

- [Espressif ESP-CSI](https://github.com/espressif/esp-csi) (Apache-2.0): API y ejemplos de CSI.
- [ESPectre](https://github.com/francescopace/espectre) (GPL-3.0), de Francesco Pace: idea de la "turbulencia espacial" como característica de movimiento. Este proyecto no reutiliza su código.
- Halperin et al., *Tool release: gathering 802.11n traces with channel state information*, SIGCOMM CCR 2011.
- Wang et al., *E-eyes: device-free location-oriented activity identification using fine-grained WiFi signatures*, MobiCom 2014.

## Licencia

[MIT](LICENSE) © 2026 Ricardo Villalobos Perez
