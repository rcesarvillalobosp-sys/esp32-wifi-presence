Binarios fusionados (cargador + particiones + aplicación) que se graban en la dirección 0:

```
esptool.py --chip esp32 write_flash 0x0 esp32-wifi-presence-<versión>-esp32.bin
```

Lo más cómodo es no descargarlos: el [instalador web](https://rcesarvillalobosp-sys.github.io/esp32-wifi-presence/) graba el adecuado para tu chip
desde Chrome o Edge y te pide la red Wi-Fi. Cambios en [CHANGELOG.md](https://github.com/rcesarvillalobosp-sys/esp32-wifi-presence/blob/main/CHANGELOG.md).
