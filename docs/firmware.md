# MARCHA v0.3.0: guía del firmware

Une el proyecto base (WiFi, portal, ThingsBoard por MQTT y OTA) con los componentes de sensores probados
en el banco de pruebas `prueba_completa_sensores` y la lógica de la muleta. Usa ESP-IDF 5.3.1.

## Compilar y flashear

```
idf.py set-target esp32      # solo si el build no es para esp32
idf.py build flash monitor
```

- El `sdkconfig` no está en el repositorio porque contiene el access token de ThingsBoard. Se genera en la
  primera compilación a partir de `sdkconfig.defaults`; después hay que poner el token en `idf.py menuconfig`
  → *ThingsBoard*.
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
| `tb_net` | Envía a ThingsBoard la cola de mensajes (`sc_outbox`) |

**Cola persistente:** los mensajes que no se pueden enviar (sin WiFi) se guardan en la memoria RTC, hasta
8. Sobreviven al deep sleep y a los reinicios del portal, pero no a quitar la alimentación. Los SOS van
siempre delante.

### Botones

| Pulsación | Acción |
|---|---|
| SOS mantenido 1 s | **Emergencia**: 3 pitidos + 3 vibraciones, enciende el GPS y envía el SOS. Cuando llega a ThingsBoard, vibra una vez |
| SOS corta | Muestra "SOS: manten 1 s" (no envía nada) |
| AUX corta | Cancela el SOS activo. Si no hay SOS, cambia la pantalla entre *marcha* y *sistema* |
| AUX mantenido 3 s | **Prueba de agarre**: pitidos, 3 s de cuenta atrás, aprieta 5 s, pitido largo y envío del máximo |

Durante un SOS se reenvía la posición cada 30 s durante 5 min. También se envía en cuanto el GPS consigue
la primera posición. Si no hay posición actual, se manda la última conocida con su antigüedad.

### Pantalla OLED

Las líneas 0 y 1 muestran el nombre y la versión, y las líneas 2 y 3 el estado de WiFi y MQTT (igual que
en la base). Las líneas 4 a 7 dependen de la pantalla:

- *Marcha*: hora, apoyos totales, carga actual (o la posición GPS durante un SOS) y una línea de estado
  (SOS, prueba de agarre, "Dormir en 10 s", mensajes pendientes).
- *Sistema*: chip del IMU, calibración del FSR, GPS y estado.

En modo portal, las líneas 2 a 5 son del portal y la muleta solo usa la 6 y la 7.

### Deep sleep

Tras **120 s sin movimiento**, la muleta guarda la ventana en curso, intenta vaciar la cola, apaga el
GPS y la OLED, activa el wake-on-motion del IMU y se duerme. Despierta al **moverla** (INT1 → GPIO34) o con
el **SOS** (GPIO33). No se duerme durante un SOS, una prueba de agarre o con un botón pulsado, ni sin IMU.
Para hacer pruebas en la mesa, desactívalo en menuconfig → *MARCHA - Energia*.

> Muchos power banks se apagan solos cuando el consumo baja mucho. Si después de dormirse la muleta ya
> no despierta, ese es el motivo. Conectada al PC por USB no pasa.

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

## Opciones de menuconfig nuevas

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
- Pruebas en el PC: `cd test/host && make` (36 comprobaciones).

## Componentes

| Componente | Estado |
|---|---|
| `board_pins`, `i2c_bus`, `imu`, `fsr`, `gps`, `buttons` | **Idénticos** a los de `prueba_completa_sensores` |
| `config_store`, `wifi_manager`, `web_portal`, `thingsboard`, `ota_update`, `app_events`, `ssd1306` | **Sin cambios** (base) |
| `oled_display` | Usa el bus I2C compartido y tiene `oled_display_power()` |
| `actuators` | Nuevo: zumbador (GPIO19) y motor (GPIO18) con patrones en cola |
| `gait` | Nuevo: algoritmo de marcha sin hardware |
| `sc_outbox` | Nuevo: cola de mensajes en memoria RTC |
| `power_manager` | Nuevo: causa del arranque y deep sleep |
| `time_sync` | Nuevo: hora por SNTP y zona horaria |
| `sensor_hub` | Nuevo: tareas y lógica de la muleta |

Cambios respecto a la base: [`main/main.c`](../main/main.c), `main/Kconfig.projbuild` (menús añadidos al final),
`components/oled_display` y `version.txt` (0.3.0). En el repositorio, además, el proyecto se llama MARCHA
(binario, red `MARCHA-XXXX`, portal, pantalla y menús) y la OLED se muestra girada 180° (`OLED_FLIP`).

## Limitaciones conocidas

- **Batería**: con el power bank por USB no se puede medir el nivel, así que no hay aviso de batería baja.
- El **portal** solo configura el WiFi (igual que la base). La longitud de zancada y los umbrales por
  portal están pendientes.
- La **línea base de 2 semanas**, la comparación y las alertas por Telegram se hacen en las cadenas de
  reglas de ThingsBoard, no en el firmware.
- La **OTA** sigue desactivada por defecto (menuconfig → ThingsBoard → `TB_OTA_ENABLE`). Compila con ella activada.
- Sin SNTP desde el último encendido, la telemetría va sin `ts` y ThingsBoard usa la hora de llegada.
