# Arquitectura del firmware

```
                 ┌──────────────── tarea Wi-Fi (ESP-IDF) ────────────────┐
 router ──ping──▶│ csi_rx(): filtra por BSSID, copia 128 B + RSSI + hora │
   ▲             └───────────────────────┬───────────────────────────────┘
   │ esp_ping (50/s)                     │ xQueueSend (cola de 64, sin bloquear)
   │                                     ▼
 wifi_csi.c                ┌──── tarea de detección (prioridad 5) ─────┐
                           │ csip_amplitudes → csip_process            │
                           │ cambios de estado → LED, MQTT, NVS        │
                           │ cada 1 s: línea JSON por la serie         │
                           └──────────────┬────────────────────────────┘
                                          ▼
                  outputs.c: LED · botón (recalibrar) · MQTT / Home Assistant
                  storage.c: calibración y red Wi-Fi en NVS

 USB ⇄ console.c (tarea «consola», prioridad 4)
        tramas Improv → improv_serial → wifi_csi_set_credentials() / estado / búsqueda de redes
        texto: calibrar · info · olvidar-wifi · reiniciar
```

## Módulos

| Archivo | Responsabilidad |
|---|---|
| `components/csi_presence/` | Algoritmo en C99 portable: amplitudes, turbulencia, Hampel, ventana de movimiento, perfil, calibración, histéresis. Sin dependencias del ESP-IDF ni memoria dinámica (`sizeof(csip_t)` ≈ 3 KB). |
| `main/wifi_csi.c` | Wi-Fi en modo estación, reconexión, CSI del L-LTF, ping continuo a la puerta de enlace, estadística de paquetes recibidos y perdidos. |
| `main/app_main.c` | Configuración desde Kconfig, carga de la calibración, tarea de detección, salida serie, cuenta atrás de recalibración. |
| `main/outputs.c` | LED de estado, botón de recalibración (3 s), cliente MQTT con LWT, descubrimiento de Home Assistant y órdenes. |
| `main/storage.c` | Calibración en NVS, versionada (una calibración incompatible se descarta), y red Wi-Fi recibida por Improv. |
| `components/improv_serial/` | Tramas y parser de Improv Wi-Fi Serial en C99, sin E/S: el firmware le pasa los bytes. Probado en el ordenador. |
| `main/console.c` | Lee el puerto de la consola (UART o USB-Serial-JTAG), atiende Improv y las órdenes de texto. Las tramas binarias se escriben directamente al controlador del puerto. |
| `web/` | Instalador (ESP Web Tools) y panel en vivo (Web Serial). La CI lo publica en GitHub Pages con los binarios fusionados. |
| `tools/` | Monitor en vivo, registro en CSV, gráficas y lector del protocolo serie (Python). |
| `tests/` | Pruebas del algoritmo en el ordenador con señales sintéticas. |

## Decisiones

- **El callback del CSI no calcula nada:** corre en la tarea del Wi-Fi y solo copia el paquete a una cola. Si la cola se llena, se cuenta como "perdido" en la línea de estado.
- **Solo el L-LTF:** está en todos los paquetes OFDM, sea cual sea el modo (legacy o HT). Las 64 subportadoras de 20 MHz bastan para este algoritmo.
- **Filtro por BSSID:** solo cuenta el CSI de los paquetes del router. El de otros dispositivos de la red tiene otra geometría y otro ritmo.
- **Sin ahorro de energía del Wi-Fi:** con el ahorro activado, la placa recibe en ráfagas y el ritmo del CSI deja de ser uniforme.
- **Red Wi-Fi sin recompilar:** el instalador web la envía por Improv y se guarda en NVS. Sin red, la placa no intenta conectar y la calibración espera a tener datos del router.
- **Consola a 115200 baudios:** es la velocidad de ESP Web Tools. El volcado crudo del CSI necesita más y se activa a mano.
- **Algoritmo separado del ESP-IDF:** se prueba en el ordenador y en la CI con gcc, y podría portarse a otra plataforma con CSI.

## Recursos

| Recurso | Uso aproximado |
|---|---|
| RAM del detector | 3 KB (`csip_t`) |
| Cola | 64 × 136 B ≈ 8,7 KB |
| CPU | Por paquete: 51 raíces cuadradas, una ordenación de 7 valores y operaciones lineales. Cada 200 ms, una varianza de 50 valores. Despreciable frente al Wi-Fi. |
| Tráfico de red | 50 pings/s de 1 byte: < 10 kbit/s |
