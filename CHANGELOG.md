# Cambios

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
