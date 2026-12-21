# MARCHA v0.4.0: guía del firmware

> La v0.4.0 es la v0.3.0 (sensores reales, mismos pines) más los avisos, las alarmas y los tests remotos de la versión MARCHA_Final.

Une el proyecto base (WiFi, portal, ThingsBoard por MQTT y OTA) con los componentes de sensores probados
en el banco de pruebas `prueba_completa_sensores` y la lógica de la muleta. Usa ESP-IDF 5.3.1.

## Compilar y flashear

```
idf.py set-target esp32      # solo si el build no es para esp32
idf.py build flash monitor
```

- El `sdkconfig` no está en el repositorio porque contiene el access token de ThingsBoard. Se genera en la
  primera compilación a partir de `sdkconfig.defaults` (que ya gira la pantalla 180° con `CONFIG_FLIP=y`).
  Después hay que poner el token en `idf.py menuconfig` → *ThingsBoard*.
- Las credenciales WiFi y la calibración del FSR están en NVS y **se conservan** al flashear, salvo que
  hagas `idf.py erase-flash`. Si la calibración se pierde, la muleta sigue funcionando (cuenta los apoyos
  con el IMU) pero no envía la carga. Para recalibrar se usó el paso 3 del banco de pruebas
  `prueba_completa_sensores`, que no está en este repositorio.

## Qué hace

Orden de arranque: NVS → causa del arranque → bus I2C → OLED → **sensores y botones** → WiFi →
ThingsBoard + hora (SNTP). Los sensores van antes del WiFi porque conectar puede tardar 15 s y un SOS no
se debe perder.

| Tarea | Qué hace |
|---|---|
| `sampling` (50 Hz) | Lee el IMU y el FSR y los pasa al algoritmo de marcha (`gait`) |
| `control` (cada 100 ms) | Botones, SOS, prueba de agarre, telemetría cada 30 s, pantalla y deep sleep |
| `tb_net` | Envía a ThingsBoard la cola de mensajes (`marcha_outbox`) |
| `remote` (cada 50 ms) | Avisos, alarmas y tests remotos (`marcha_remote`) |

**Cola persistente:** los mensajes que no se pueden enviar (sin WiFi) se guardan en la memoria RTC, hasta
8. Sobreviven al deep sleep y a los reinicios del portal, pero no a quitar la alimentación. Los SOS van
siempre delante.

### Botones

| Pulsación | Acción |
|---|---|
| SOS mantenido 1 s | **Emergencia**: 3 pitidos + 3 vibraciones, enciende el GPS y envía el SOS. Cuando llega a ThingsBoard, vibra una vez |
| SOS corta | Muestra "SOS: manten 1 s" (no envía nada) |
| AUX corta | Cancela el SOS activo. Si no hay SOS, cambia la pantalla entre *marcha* y *sistema* |
| AUX mantenido 1 s **con un aviso en pantalla** | Confirma el aviso: borra el texto y apaga zumbador y motor. Mientras haya aviso, AUX no hace otra cosa (salvo cancelar un SOS activo) |
| AUX mantenido 3 s | **Prueba de agarre**: pitidos, 3 s de cuenta atrás, aprieta 5 s, pitido largo y envío del máximo |

Durante un SOS se reenvía la posición cada 30 s durante 5 min. También se envía en cuanto el GPS consigue
la primera posición. Si no hay posición actual, se manda la última conocida con su antigüedad.

### Pantalla OLED

Las líneas 0 y 1 muestran el nombre y la versión, y las líneas 2 y 3 el estado de WiFi y MQTT (igual que
en la base). Las líneas 4 a 7 dependen de la pantalla:

- *Marcha*: hora, apoyos totales, carga actual (o la posición GPS durante un SOS) y una línea de estado
  (SOS, prueba de agarre, "Dormir en 10 s", mensajes pendientes).
- *Sistema*: chip del IMU, calibración del FSR, GPS y estado.

Con un aviso activo, las líneas 4 a 7 muestran su texto (64 caracteres, sin tildes) hasta confirmarlo.

En modo portal, las líneas 2 a 5 son del portal y la muleta solo usa la 6 y la 7.

### Deep sleep

Tras **120 s sin movimiento**, la muleta guarda la ventana en curso, intenta vaciar la cola, apaga el
GPS y la OLED, activa el wake-on-motion del IMU y se duerme. Despierta al **moverla** (INT1 → GPIO34) o con
el **SOS** (GPIO33). No se duerme durante un SOS, una prueba de agarre o con un botón pulsado, ni sin IMU.
Para hacer pruebas en la mesa, desactívalo en menuconfig → *MARCHA - Energia*.

> Muchos power banks se apagan solos cuando el consumo baja mucho. Si después de dormirse la muleta ya
> no despierta, ese es el motivo. Conectada al PC por USB no pasa.

**Con alarmas programadas** también despierta sola antes de la próxima: 90 s de margen más un 2 % del tiempo
dormido, porque el reloj interno se desvía. No se duerme si falta menos de 3 min para una alarma, durante un
test remoto ni en los 10 min siguientes a un aviso sin confirmar.

Al despertar con el SOS, el arranque tarda un poco: mantén el botón unos 1,5 s.

## Datos en ThingsBoard

### Telemetría de marcha (cada 30 s)

Si la hora está sincronizada por SNTP, se envía con `ts`, así que los datos guardados en la cola quedan
fechados cuando se midieron.

| Clave | Significado |
|---|---|
| `apoyos` | Apoyos de la muleta en la ventana |
| `apoyos_marcha` | Apoyos dentro de tramos de marcha (3 o más seguidos, separados menos de 2,5 s) |
| `t_marcha_s` | Segundos caminando |
| `paradas` | Tramos de marcha que han terminado |
| `tramo_max_s` | Tramo continuo más largo |
| `cadencia_apm` | Apoyos por minuto caminando *(solo si se ha caminado)* |
| `intervalo_ms` | Intervalo medio entre apoyos *(solo si se ha caminado)* |
| `variab_pct` | Variabilidad del intervalo (coeficiente de variación) *(con 2 o más intervalos)* |
| `carga_media_pct`, `carga_max_pct` | Carga máxima de cada apoyo: media y máximo *(solo con FSR calibrado)* |
| `activo_s` | Segundos con movimiento según el IMU |
| `apoyos_total` | Contador acumulado (se guarda en NVS) |
| `acc_g`, `gyro_dps` | Última lectura del IMU (`gyro_dps` solo si el chip tiene giroscopio) |
| `fsr_mv`, `carga_pct` | Última lectura del FSR |

Las métricas sin datos **no se envían**, en vez de mandar −1: así no estropean las medias ni las
gráficas de ThingsBoard.

### SOS

- `{"sos":true,"sos_origen":"boton","sos_evento":"inicio|posicion|repetido","gps_valido":…,"lat":…,"lon":…,"gps_edad_s":…,"gps_sat":…,"gps_hdop":…,"maps":"https://maps.google.com/?q=…","gps_vista":…}`
- Fin: `{"sos":false,"sos_evento":"cancelado|tiempo"}`

`gps_valido` es `true` solo si la posición es actual (de menos de 10 s). Con `lat`/`lon` pero
`gps_valido:false`, es la última posición conocida, de hace `gps_edad_s` segundos.

### Prueba de agarre

`agarre_max_mv` y `agarre_max_pct` (este solo con el FSR calibrado).

### Atributos de cliente (al conectar)

`app_version`, `imu_chip`, `imu_giroscopio`, `fsr_presente`, `fsr_calibrado`, `fsr_cero_mv`,
`fsr_lleno_mv`, `fuente_apoyos` (`fsr`/`imu`), `gps_presente`, `causa_arranque`
(`encendido`, `movimiento`, `boton_sos`, `reinicio`, `error`, `caida_tension`…), `despertares`,
`deep_sleep`, `sleep_inactividad_s`, `telemetria_s`, `cola_descartados`.

**Para la regla de Telegram:** dispara la alarma con `sos == true` y usa `${maps}` en el mensaje.

## Control remoto desde ThingsBoard

Mismos métodos y formatos que en MARCHA_Final, así que la app no tiene que cambiar.

| RPC | Qué hace |
|---|---|
| `aviso` `{"zumbador":true,"vibrador":true,"texto":"…"}` | Suena o vibra hasta confirmarlo con AUX (máximo 10 min) y muestra el texto |
| `parar_aviso` `{}` | Quita el aviso |
| `marcha_signal` `{"text":"…"}` | Vibra 3 s y deja el texto hasta AUX. Máximo 64 bytes |
| `marcha_alarm_list`, `marcha_alarm_upsert`, `marcha_alarm_delete` | Hasta 8 alarmas (una fecha, diarias o por días de la semana) guardadas en NVS. Vibran y suenan 3 s |
| `marcha_test_status`, `_start`, `_result`, `_finish`, `_cancel` | Tests de apoyos (`steps`), velocidad (`speed`) y fuerza (`force`) |

- **Atributos compartidos:** `intensidad_zumbador` e `intensidad_vibrador` (0 silencia; de 1 a 100 enciende, sin
  niveles intermedios) y `texto_oled`.
- **Lo que publica:** el atributo de cliente `marcha_alarm_state` y la telemetría `marcha_test_result`.
- **El SOS manda:** corta cualquier aviso. Mientras dura, `marcha_signal` responde `busy_acknowledge_AUX` y las
  alarmas esperan a que termine.
- **Dormida no recibe órdenes:** sin WiFi, un RPC a la muleta en deep sleep caduca. Las alarmas sí funcionan,
  porque se guardan en la muleta.
- **Test de fuerza:** responde en newtons, y el FSR solo mide un porcentaje. Está desactivado hasta que midas
  con una báscula a cuántos newtons equivale el 100 % y lo pongas en menuconfig.

## Opciones de menuconfig nuevas

- **MARCHA - Avisos, alarmas y tests remotos**: permitir avisos, duración máxima sin confirmar, tests de
  movimiento y de fuerza, y newtons al 100 % del FSR.
- **MARCHA - Sensores y actuadores**: pulsaciones largas, umbral del wake-on-motion, muestreo,
  periodo de telemetría, reenvío y duración del SOS, GPS siempre encendido y duración de la prueba de agarre.
- **MARCHA - Energia**: deep sleep sí/no, segundos de inactividad y tiempo para vaciar la cola.
- **MARCHA - Hora**: servidor SNTP y zona horaria (por defecto, la peninsular española).

## Algoritmo de marcha

- Con el **FSR calibrado**, cada apoyo es una subida de la carga por encima del 25 %, con histéresis
  al 12 %. El IMU solo se usa para saber si hay movimiento.
- **Sin calibrar**, cada apoyo es un pico de aceleración dinámica de 0,35 g o más (el golpe de la muleta).
- Los umbrales están en `gait_default_config()` ([`components/gait/gait.c`](../components/gait/gait.c)). Son valores de partida y hay
  que ajustarlos caminando con la muleta.
- Pruebas en el PC: `cd test/host && make` (36 comprobaciones del algoritmo, más las de tests, avisos y alarmas;
  estas últimas usan el cJSON de ESP-IDF y necesitan `IDF_PATH`).

## Componentes

| Componente | Estado |
|---|---|
| `board_pins`, `i2c_bus`, `imu`, `fsr`, `gps`, `buttons` | **Idénticos** a los de `prueba_completa_sensores` |
| `config_store`, `wifi_manager`, `web_portal`, `ota_update`, `app_events`, `ssd1306` | **Sin cambios** (base) |
| `oled_display` | Usa el bus I2C compartido y tiene `oled_display_power()`. Aplica `CONFIG_FLIP` (v0.4.0) |
| `thingsboard` | Base + recepción de RPC y atributos compartidos (v0.4.0) |
| `actuators` | Nuevo: zumbador (GPIO19) y motor (GPIO18) con patrones en cola |
| `gait` | Nuevo: algoritmo de marcha sin hardware |
| `marcha_outbox` | Nuevo: cola de mensajes en memoria RTC |
| `power_manager` | Nuevo: causa del arranque y deep sleep. Despertar por temporizador (v0.4.0) |
| `time_sync` | Nuevo: hora por SNTP y zona horaria |
| `sensor_hub` | Nuevo: tareas y lógica de la muleta |
| `marcha_remote` | v0.4.0: tarea que une avisos, alarmas y tests con `sensor_hub` |
| `avisos`, `marcha_reminders`, `marcha_tests` | v0.4.0: traídos de MARCHA_Final |

Ficheros de la base modificados en la v0.3.0: `main/main.c`, `main/Kconfig.projbuild` (menús añadidos al final),
`components/oled_display` y `version.txt`.

## Limitaciones conocidas

- **Batería**: con el power bank por USB no se puede medir el nivel, así que no hay aviso de batería baja.
- El **portal** solo configura el WiFi (igual que la base). La longitud de zancada y los umbrales por
  portal están pendientes.
- La **línea base de 2 semanas**, la comparación y las alertas por Telegram se hacen en las cadenas de
  reglas de ThingsBoard, no en el firmware.
- La **detección de caídas** de MARCHA_Final no está incluida: necesita giroscopio y fuerza en newtons.
- La **OTA** sigue desactivada por defecto (menuconfig → ThingsBoard → `TB_OTA_ENABLE`). Compila con ella activada.
- Sin SNTP desde el último encendido, la telemetría va sin `ts` y ThingsBoard usa la hora de llegada.
