# Teoría: cómo se detecta a una persona con el Wi-Fi

## 1. Qué es el CSI

Una señal Wi-Fi 802.11 (OFDM) reparte los datos en muchas **subportadoras**: 64 en un canal de
20 MHz, espaciadas 312,5 kHz. Al principio de cada paquete hay un símbolo de entrenamiento
conocido, el **L-LTF**. El receptor compara lo que recibe con lo que sabe que se envió y estima,
para cada subportadora *k*, la respuesta del canal:

    H(f_k) = |H(f_k)| · e^{j·∠H(f_k)}

Ese conjunto de números complejos es el **Channel State Information (CSI)**. El ESP32 lo entrega
en cada paquete recibido, como pares de enteros con signo (parte imaginaria, parte real) por
subportadora: 128 bytes para las 64 del L-LTF.

## 2. Por qué cambia con una persona

Entre el router y el ESP32 la señal llega por muchos caminos: directo, rebotes en paredes, suelo,
muebles. El canal es la suma de todos:

    H(f) = Σ_i a_i · e^{−j·2π·f·τ_i}

Cada camino tiene una atenuación *a_i* y un retardo *τ_i*. El cuerpo humano, que es casi todo
agua, absorbe y refleja a 2,4 GHz:

- **Si la persona se mueve**, cambian los retardos de los caminos que la tocan. Como
  λ = 12,5 cm, basta un desplazamiento de unos centímetros para que esas contribuciones giren de
  fase. Las subportadoras pasan de sumarse a restarse: el perfil de amplitudes ondula en el tiempo.
- **Si la persona está quieta**, los caminos son distintos a los de la sala vacía, pero estables.
  El perfil de amplitudes queda desplazado de forma fija respecto a la referencia, con un leve
  vaivén por la respiración.

Por eso el detector usa dos indicadores distintos.

## 3. Indicador de movimiento: varianza de la turbulencia

Para cada paquete se calcula la **turbulencia**: el coeficiente de variación de las amplitudes
entre las subportadoras útiles.

    t = σ(|H_k|) / μ(|H_k|)        (k en las subportadoras útiles)

- **Invariante a la ganancia:** si la ganancia automática del receptor (AGC) multiplica todas las amplitudes por *g*, *t* no cambia. Por eso no hace falta fijar la ganancia.
- **Sensible al movimiento:** cuando el multitrayecto se mueve, la "ondulación" del perfil cambia de forma y *t* fluctúa paquete a paquete.

La puntuación de movimiento es la **varianza de *t* en una ventana de 1 s**, después de un
**filtro de Hampel**: ventana de 7 paquetes y umbral de 3 MAD. El filtro sustituye por la mediana
los picos aislados que produce, por ejemplo, un paquete con interferencia.

La idea de usar el coeficiente de variación entre subportadoras como "turbulencia" está descrita
en el proyecto ESPectre (ver referencias). Esta implementación es propia.

## 4. Indicador de presencia: desplazamiento del perfil

Se normaliza el perfil de cada paquete por su media (de nuevo, invariante a la AGC):

    p_k = |H_k| / μ(|H_k|)

Y se suaviza con una media móvil exponencial de constante ≈ 3 s:

    p̄_k ← p̄_k + α·(p_k − p̄_k),   α = 1 / (3 s · paquetes/s)

La puntuación de presencia es la diferencia relativa media con el **perfil de referencia** *b_k*,
que se mide durante la calibración con la sala vacía:

    P = Σ_k |p̄_k − b_k| / Σ_k b_k

La media de 3 s elimina el ruido de cada paquete. Un cambio estable del multitrayecto, como el de
una persona sentada, se mantiene.

## 5. Calibración y umbrales

Con la sala vacía, durante *N* segundos (30 por defecto):

1. La primera mitad promedia el perfil normalizado: es la referencia *b_k*.
2. La segunda mitad mide la media μ y la desviación σ de las dos puntuaciones, con la sala vacía.
3. Umbral = max(mínimo, μ + k·σ). Por defecto, *k* = 4 para el movimiento y 5 para la presencia.
   El mínimo evita umbrales absurdos si la calibración fue excepcionalmente estable; para la
   presencia es un 1,5 % de cambio medio del perfil.

La calibración se guarda en la memoria NVS y se reutiliza en los siguientes arranques. Se repite
manteniendo 3 s el botón BOOT o publicando `calibrar` en el tema MQTT de órdenes.

## 6. Decisión

Cada 200 ms (5 veces por segundo):

- **Histéresis:** un indicador se activa tras 2 evaluaciones seguidas por encima de su umbral y se desactiva tras 5 seguidas por debajo. Así se evita el parpadeo del estado.
- **Prioridad:** movimiento > presencia > vacío.
- **Retención:** tras la última detección, el estado se mantiene en "presencia" durante 5 s (configurable). Así una persona que deja de moverse un instante no pasa a "vacío".
- **Deriva del entorno:** mientras la sala está vacía, el perfil de referencia se adapta muy despacio (constante de ≈ 40 s a 50 Hz). Así absorbe cambios lentos como la temperatura o el movimiento de la vegetación exterior.

## 7. Elección de subportadoras

En el búfer del ESP32, el L-LTF de 20 MHz está ordenado 0…31 y después −32…−1.

| Índices del búfer | Contenido | ¿Se usan? |
|---|---|---|
| 0 | Continua (DC) | No |
| 1 | +1 | No (en ESP32-C3/S3 los primeros 4 bytes pueden ser inválidos) |
| 2–26 | +2…+26 | Sí |
| 27–37 | Bandas de guarda | No |
| 38–63 | −26…−1 | Sí |

En total se usan 51 subportadoras.

## 8. Generación de tráfico

El ESP32 solo obtiene CSI de los paquetes que recibe. Para tener un ritmo estable, el firmware
hace **ping a la puerta de enlace** 50 veces por segundo. Cada respuesta del router trae su CSI,
y solo se aceptan los paquetes cuyo transmisor es el router (BSSID). El ahorro de energía del
Wi-Fi está desactivado para que el ritmo no varíe.

## Referencias

- Espressif, *ESP-CSI*: <https://github.com/espressif/esp-csi> (Apache-2.0). API de CSI y ejemplos de referencia.
- F. Pace, *ESPectre*: <https://github.com/francescopace/espectre> (GPL-3.0). Detección de movimiento por CSI con la turbulencia espacial como característica. No se ha copiado código.
- D. Halperin, W. Hu, A. Sheth, D. Wetherall, "Tool release: gathering 802.11n traces with channel state information", *ACM SIGCOMM CCR*, 2011.
- Y. Wang et al., "E-eyes: device-free location-oriented activity identification using fine-grained WiFi signatures", *ACM MobiCom*, 2014.
- F. R. Hampel, "The influence curve and its role in robust estimation", *JASA*, 1974.
