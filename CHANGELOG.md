# Cambios

## 1.1.0 — 2026-11-28

- **Instalador web** (GitHub Pages): ESP Web Tools graba el firmware desde Chrome o Edge y pide
  la red Wi-Fi por Improv; **panel en vivo** por Web Serial con estado, puntuaciones, umbrales y
  órdenes.
- **Improv Wi-Fi Serial** en el firmware (`components/improv_serial`, `main/console.c`): enviar
  red, estado, información y búsqueda de redes. Con pruebas en el ordenador.
- **Red Wi-Fi en NVS:** sin recompilar; si la nueva red falla, vuelve a la anterior.
- **Órdenes por la consola:** `calibrar`, `info`, `olvidar-wifi`, `reiniciar`.
- La calibración espera a tener conexión con el router.
- Consola a 115200 baudios (el volcado crudo del CSI necesita subirla a 921600).
- LED y botón por defecto según el chip (C3: botón en GPIO9).
- **CI:** binario fusionado por chip, variante con consola USB-Serial-JTAG, despliegue de la
  página y Release automática al etiquetar.

## 1.0.0 — 2026-11-28

Primera versión.

- **Algoritmo `csi_presence` (C99):**
  - turbulencia entre subportadoras con filtro de Hampel;
  - varianza de 1 s para el movimiento;
  - perfil normalizado con media de 3 s para la presencia;
  - calibración en sala vacía (μ + k·σ con mínimos);
  - histéresis, retención y adaptación a la deriva.
- **Firmware ESP-IDF v5.4:**
  - Wi-Fi en modo estación con reconexión y CSI del L-LTF filtrado por BSSID;
  - ping a la puerta de enlace a 50 Hz;
  - calibración en NVS y LED de estado;
  - botón de recalibración;
  - MQTT con LWT, órdenes y descubrimiento de Home Assistant.
- **Herramientas de Python:** monitor en vivo, registro en CSV, gráficas y lector del protocolo.
- **Pruebas:** algoritmo con señales sintéticas y lector del protocolo.
- **CI:** compilación para ESP32, ESP32-S3 y ESP32-C3, en variante serie y MQTT.
