<p align="center">
  <img src="docs/img/marcha-logo.svg" alt="Logo de MARCHA: Muleta de Análisis y Registro Continuo de HAbilidad motora" width="720">
</p>

# MARCHA: memoria técnica

**Muleta de Análisis y Registro Continuo de HAbilidad motora**

**Sistemas Basados en Computador (SBC) · Grado en Ingeniería de Computadores**
ETSI Sistemas Informáticos · Universidad Politécnica de Madrid

Con la colaboración del **Centro de Esclerosis Múltiple Alicia Koplowitz**.

| | |
| --- | --- |
| Versión del firmware | 0.4.0 |
| Plataforma | ESP32 (ESP-IDF 5.3.1, FreeRTOS) |
| Nube | ThingsBoard Cloud (Europa) por MQTT sobre TLS |
| Estado | Prototipo académico. **No validado para uso clínico ni para emergencias reales** |

## Índice

1. [Grupo](#1-grupo)
2. [Objetivo del proyecto](#2-objetivo-del-proyecto)
3. [Prototipo final](#3-prototipo-final)
4. [Lista de componentes (BOM)](#4-lista-de-componentes-bill-of-materials-bom)
5. [Arquitectura del sistema (SysML)](#5-arquitectura-del-sistema-sysml)
6. [Diseño electrónico y conexiones](#6-diseño-electrónico-y-conexiones)
7. [Casos de uso y vídeos demostrativos](#7-casos-de-uso-y-vídeos-demostrativos)
8. [Evidencias sobre la implementación de los retos](#8-evidencias-sobre-la-implementación-de-los-retos-de-la-asignatura)
9. [Pruebas realizadas](#9-pruebas-realizadas)
10. [Limitaciones y aspectos de mejora](#10-limitaciones-y-aspectos-de-mejora)
11. [Coste y dedicación reales](#11-coste-y-dedicación-reales)
12. [Versiones de software y puesta en marcha](#12-versiones-de-software-y-puesta-en-marcha)
13. [Estructura del repositorio](#13-estructura-del-repositorio)

---

## 1. Grupo

**Código de grupo:** SBC26M02 - CIM41

| Miembro | Nombre y apellidos | Rol |
| --- | --- | --- |
| 1 | Álvaro Alonso Bayarriz | Jefe de equipo |
| 2 | Juan Manuel Jiménez Pascual | Participante |
| 3 | Luis Tereso Silva | Participante |
| 4 | Yzan Martínez Manzano | Participante |

El grupo fue el primero en proponer la idea original del proyecto (inicialmente un bastón, *SmartCane*), y el profesorado tiene constancia de ello. En noviembre de 2026 el bastón pasó a ser una muleta (*SmartCrutch*), y en diciembre el proyecto pasó a llamarse **MARCHA**.

## 2. Objetivo del proyecto

### 2.1. Problema

Las personas ya diagnosticadas de **Esclerosis Múltiple (EM)** o **Esclerosis Lateral Amiotrófica (ELA)** que caminan con ayuda pueden ver cambiar su movilidad con el tiempo. Hoy esos cambios se valoran sobre todo en la consulta, de forma puntual. Al equipo se le indicó, como referencia, la escala **EDSS**, que se usa para medir la mejora o el empeoramiento en la EM.

### 2.2. Objetivo

Construir una muleta que registre **de forma objetiva y continua** cómo camina la persona en su día a día, y que permita saber si su marcha **mejora, se mantiene o empeora**. Además, la muleta permite pedir ayuda con un botón SOS que envía la ubicación.

### 2.3. Requisitos

| ID | Requisito | Cómo se cubre |
| --- | --- | --- |
| RF-01 | Medir tiempo caminando, continuidad, paradas y cadencia | IMU y FSR, algoritmo `gait` (sección 5.4) |
| RF-02 | Medir el peso que se carga en la muleta | FSR402 en la empuñadura, calibrado de 0 % a 100 % |
| RF-03 | Prueba de agarre periódica | Mantener AUX 3 s: prueba de fuerza de 5 s |
| RF-04 | Pedir ayuda con ubicación | Mantener SOS 1 s: alarma con posición GPS |
| RF-05 | Enviar los datos a la nube | MQTT a ThingsBoard por el Wi-Fi de casa o el del móvil |
| RF-06 | Comparar con una línea base personal | Dos primeras semanas de uso, calculada en ThingsBoard |
| RF-07 | Avisar a cuidadores y profesionales | Panel de ThingsBoard, bot de Telegram y app MARCHA |
| RF-08 | Avisos y recordatorios en la muleta | Avisos desde ThingsBoard y hasta 8 alarmas programadas, con zumbador, vibración y texto en la OLED |
| RF-09 | Pruebas guiadas a distancia | Tests remotos de apoyos, velocidad y fuerza |
| RNF-01 | Eficiencia energética | *Deep sleep* tras 120 s sin movimiento; GPS apagado salvo en un SOS |
| RNF-02 | Configuración sin programar | Punto de acceso Wi-Fi con portal web |
| RNF-03 | Actualización remota | OTA por MQTT con vuelta atrás |
| RNF-04 | No perder datos sin conexión | Cola de 8 mensajes en memoria RTC, con el SOS primero |

### 2.4. Decisiones de alcance

El grupo descartó el sensor de luz (LDR) y el módulo GSM/LTE por presupuesto, y la detección de caídas, la geovalla y los ultrasonidos por tiempo y por criterio del grupo. Las comunicaciones con la muleta van solo por MQTT, sin HTTP. El prototipo se alimenta con una batería externa de móvil, sin batería interna.

## 3. Prototipo final

| Vista lateral | Caja trasera | Mango desde arriba |
| --- | --- | --- |
| <img src="docs/img/final-lateral.jpg" alt="Muleta MARCHA terminada, vista lateral con el mango y la caja trasera" width="270"> | <img src="docs/img/final-caja.jpg" alt="Caja trasera de MARCHA con el logo y los nombres del equipo" width="270"> | <img src="docs/img/final-mango.jpg" alt="Mango de MARCHA con la pantalla OLED y el botón SOS, visto desde arriba" width="270"> |

*Versión final de la muleta: el mango blanco con la pantalla OLED, la caja trasera cerrada con el logo de MARCHA y los nombres del equipo, y la ranura superior para la conexión USB de la batería.*

<p align="center"><img src="docs/img/prototipo.jpg" alt="Prototipo de MARCHA durante las pruebas, con la caja abierta" width="320"></p>

*Prototipo durante las pruebas, antes de cerrar la caja. Fotograma del [vídeo del proyecto](docs/video/MARCHA_SBC26M02.mp4).*

### 3.1. Diseño mecánico

| Mango | Botón SOS | Caja trasera |
| --- | --- | --- |
| <img src="docs/img/foto-mango.jpg" alt="Mango con la pantalla OLED y el sensor de fuerza" width="250"> | <img src="docs/img/foto-boton-sos.jpg" alt="Botón SOS rojo en el lateral del mango" width="250"> | <img src="docs/img/foto-caja.jpg" alt="Caja trasera abierta con la ESP32 y el cableado" width="250"> |

| Montaje interior del mango | Montaje interior de la caja |
| --- | --- |
| <img src="docs/img/montaje-mango.jpg" alt="Interior del mango: cables, botón SOS, sensor FSR, zumbador, motor vibrador y botón auxiliar" width="380"> | <img src="docs/img/montaje-caja.jpg" alt="Interior de la caja: dos protoboards, ESP32, GPS, IMU y cables" width="380"> |

- **Muleta:** de codo (antebrazo), el modelo habitual en España.
- **Mango:** blanco, impreso en 3D en dos mitades. Lleva la pantalla OLED, el sensor de fuerza, los dos pulsadores, el zumbador y el motor de vibración.
  - **Pantalla:** va en una caja cerrada con un bisel aparte, inclinada 25° hacia quien camina. La ventana mide 30,5 × 16 mm y la placa se sujeta con 4 postes para tornillos M3. La pantalla está montada al revés, así que el firmware la gira 180°.
  - **Pulsador SOS:** en el lateral izquierdo, atrás.
  - **Pulsador AUX:** en el lateral derecho, delante.
- **Caja trasera:** blanca, enganchada detrás del tubo. Contiene dos protoboards con la ESP32, el GPS y la IMU, y de ella sale el cableado hacia el mango.
- **Piezas impresas en 3D:** todos los modelos están en [docs/STL](docs/STL).

| Pieza | Medidas del modelo (X × Y × Z) |
| --- | --- |
| [Mango Parte Superior](docs/STL/Mango%20Parte%20Superior.stl) | 124,0 × 39,4 × 34,7 |
| [Mango Parte Inferior](docs/STL/Mango%20Parte%20Inferior.stl) | 152,0 × 154,2 × 84,5 |
| [Botón SOS](docs/STL/Boton%20SOS.stl) | 14,0 × 13,5 × 8,4 |
| [Botón Auxiliar](docs/STL/Boton%20Auxiliar.stl) | 14,0 × 13,5 × 5,0 |
| [Base SF](docs/STL/Base%20SF.stl) | 26,0 × 26,0 × 3,0 |
| [Cubierta SF](docs/STL/Cubierta%20SF.stl) | 18,6 × 18,6 × 4,5 |
| [Caja Proto](docs/STL/Caja%20Proto.stl) | 164,4 × 165,3 × 131,5 |
| [Tapa Proto](docs/STL/Tapa%20Proto.stl) | 18,0 × 180,0 × 104,0 |
| [Extensión Proto](docs/STL/Extension%20Proto.stl) | 104,0 × 155,0 × 25,0 |
| [Extensión Tapa](docs/STL/Extension%20Tapa.stl) | 25,0 × 155,0 × 104,0 |
| [Seguro Proto](docs/STL/Seguro%20Proto.stl) | 16,0 × 20,0 × 4,0 |
| [Extensor Tornillo](docs/STL/Extensor%20Tornillo.stl) | 9,4 × 9,4 × 30,0 |
| [Batería Protector](docs/STL/Bateria%20Protector.stl) | 93,5 × 144,5 × 13,0 |
| [Logo MARCHA completo en relieve](docs/STL/MARCHA_logo_completo_relieve.stl) | 150,0 × 48,0 × 1,5 |
| [Logo MARCHA recortado en relieve](docs/STL/MARCHA_logo_imprimible_relieve%20recortado.stl) | 37,2 × 41,5 × 1,5 |

Las medidas salen de los propios ficheros. El formato STL no guarda la unidad; las piezas se diseñaron en milímetros.

### 3.2. Identidad visual

| Logo principal | A una tinta |
| --- | --- |
| <img src="docs/img/marcha-logo-color.svg" alt="Logo de MARCHA en color" width="380"> | <img src="docs/img/marcha-logo.svg" alt="Logo de MARCHA en negro" width="380"> |

El símbolo muestra una muleta de codo en tres posiciones, como las fases de un paso. La línea de pulso que subraya el nombre representa la telemetría de la marcha. Los SVG están en [docs/img](docs/img).

## 4. Lista de componentes (Bill of Materials, BOM)

| Componente / modelo | Fabricante | Ref. fabricante | Cantidad | Función | Ubicación |
| --- | --- | --- | ---: | --- | --- |
| ESP32 NodeMCU (ESP32-WROOM-32, micro-USB) | AZ-Delivery | — | 1 | Procesamiento y comunicaciones | Caja |
| IMU con pines SA0, INT1 e INT2 | Por confirmar | Por confirmar | 1 | Apoyos, actividad y despertar | Caja |
| Sensor de fuerza resistivo | Interlink | FSR402 (SEN-09375) | 1 | Carga en la empuñadura y agarre | Mango |
| Ultimate GPS Breakout (MTK3339, PA6H) | Adafruit | 746 | 1 | Posición durante un SOS | Caja |
| Pila de botón para el GPS | — | CR1220 | 1 | Mantener el reloj y los datos del GPS | Caja |
| Pantalla OLED 128×64 I²C | — | OEL9M1050 | 1 | Estado, hora y datos | Mango |
| Pulsador | — | IT5110RO | 2 | SOS y AUX | Mango |
| Zumbador electromecánico de 3 V | — | ZBELA03 | 1 | Avisos sonoros | Mango |
| Motor de vibración de 3 V | — | MM00VBR | 1 | Avisos hápticos | Mango |
| Transistor NPN | — | BC337 | 2 | Control del zumbador y del motor | Caja |
| Diodo | — | 1N4148 | 2 | Protección frente a la carga inductiva | Caja |
| Resistencias | — | 1 kΩ ×2, 10 kΩ ×4 | 6 | Bases de los transistores, divisor del FSR y pull-up del SOS | — |
| Condensador electrolítico | — | 100-470 µF | 1 | Picos de corriente del motor | Caja |
| Batería externa USB (power bank) | — | — | 1 | Alimentación por micro-USB | — |
| Muleta de codo | — | — | 1 | Estructura | — |

Las hojas de datos que se usaron son las del ESP32, el GPS (Adafruit y GlobalTop PA6H, comandos PMTK), la OLED (SSD1306 y SH1106), el MPU-6050, el FSR y el motor MM00VBR. Las tiendas y precios de referencia están en la sección 11.1.

> **IMU:** el anteproyecto preveía un MPU-6050, pero el escáner I²C del montaje encontró el sensor en la dirección 0x1C. Esa dirección encaja con un acelerómetro NXP MMA845x, sin giroscopio. El firmware detecta el chip leyendo su registro WHO_AM_I y envía el modelo en el atributo `imu_chip`.

## 5. Arquitectura del sistema (SysML)

### 5.1. Diagrama de definición de bloques (BDD)

![BDD del sistema](docs/img/sysml-bdd.svg)

El sistema tiene cuatro partes: la muleta, ThingsBoard, el bot de Telegram y la app MARCHA. La muleta se divide en el mango (interfaz y actuadores), la caja trasera (procesamiento y sensores) y la batería.

### 5.2. Diagrama de bloques internos (IBD)

![Interfaces del sistema](docs/img/sysml-ibd.svg)

La muleta solo habla con ThingsBoard, por MQTT sobre TLS. ThingsBoard guarda los datos, los muestra en el panel clínico y, mediante su integración con Telegram y la cadena de reglas, responde a la app MARCHA. Así la app no necesita un servidor propio.

### 5.3. Arquitectura lógica del firmware

![Módulos del firmware](docs/img/sysml-firmware.svg)

Cada sensor y actuador es un componente de ESP-IDF independiente, dentro de `components/`. La lógica de la muleta está en [`sensor_hub`](components/sensor_hub/sensor_hub.c) y se reparte en cuatro tareas de FreeRTOS:

| Tarea | Periodo | Prioridad | Función |
| --- | --- | ---: | --- |
| `sampling` | 20 ms (50 Hz) | 6 | Lee la IMU y el FSR y los pasa al algoritmo de marcha |
| `control` | 100 ms | 5 | Botones, SOS, GPS, prueba de agarre, telemetría, pantalla y *deep sleep* |
| `tb_net` | Por evento | 3 | Envía la cola de mensajes a ThingsBoard, con el SOS delante |
| `remote` | 50 ms | 2 | Avisos, alarmas y tests remotos ([`marcha_remote`](components/marcha_remote/marcha_remote.c)) |

Los mensajes que no se pueden enviar se guardan en [`marcha_outbox`](components/marcha_outbox/marcha_outbox.c), una cola de 8 mensajes en memoria RTC. Sobreviven al *deep sleep* y a los reinicios, pero no a quitar la alimentación.

**Orden de arranque:** NVS → causa del arranque → bus I²C → OLED → sensores y botones → Wi-Fi → ThingsBoard y hora (SNTP). Los sensores arrancan antes que el Wi-Fi porque conectar puede tardar 15 s y un SOS no se debe perder.

### 5.4. Algoritmo de marcha

El algoritmo está en [`gait.c`](components/gait/gait.c), sin dependencias del hardware, para poder probarlo en el PC.

- **Con el FSR calibrado:** cada apoyo es una subida de la carga por encima del 25 %, con histéresis en el 12 %. La IMU solo indica si hay movimiento.
- **Sin calibrar:** cada apoyo es un pico de aceleración dinámica de 0,35 g o más, el golpe de la muleta contra el suelo.
- **Tramo de marcha:** 3 o más apoyos seguidos, separados menos de 2,5 s y al menos 300 ms.
- **Cada 30 s** se calculan los apoyos, el tiempo caminando, las paradas, el tramo más largo, la cadencia, el intervalo medio entre apoyos, su variabilidad (coeficiente de variación) y la carga media y máxima.

Los umbrales son valores de partida y hay que ajustarlos caminando con la muleta.

### 5.5. Control remoto: avisos, alarmas y tests

Desde la versión 0.4.0, ThingsBoard puede enviar órdenes a la muleta por RPC (llamadas remotas) y por atributos compartidos:

| Orden (RPC) | Qué hace en la muleta |
| --- | --- |
| `aviso` `{"zumbador":true,"vibrador":true,"texto":"…"}` | Suena o vibra y muestra el texto hasta que se confirma con AUX (como mucho 10 min) |
| `parar_aviso` | Quita el aviso |
| `marcha_signal` `{"text":"…"}` | Vibra 3 s y deja el texto (hasta 64 bytes) hasta pulsar AUX |
| `marcha_alarm_list`, `_upsert`, `_delete` | Gestiona hasta 8 alarmas (una fecha, diarias o por días de la semana), guardadas en NVS |
| `marcha_test_status`, `_start`, `_result`, `_finish`, `_cancel` | Tests guiados de apoyos (`steps`), velocidad (`speed`) y fuerza (`force`) |

- **Atributos compartidos:** `intensidad_zumbador` e `intensidad_vibrador` (0 silencia; de 1 a 100 enciende) y `texto_oled`.
- **Lo que publica:** el atributo `marcha_alarm_state` y la telemetría `marcha_test_result`.
- **Confirmar un aviso:** mantener AUX 1 s borra el texto y apaga el zumbador y el motor.
- **Prioridad del SOS:** corta cualquier aviso; mientras dura, las alarmas esperan.
- **Muleta dormida:** sin Wi-Fi no recibe órdenes y el RPC caduca. Las alarmas sí suenan, porque están guardadas en la muleta.

### 5.6. Línea base y evolución

Las **dos primeras semanas** de uso forman la línea base de cada persona. Después, cada medida se compara con su propia línea base, no con una media general. El cálculo y los avisos por empeoramiento se hacen en **ThingsBoard**, no en la muleta. La configuración de ThingsBoard no está en este repositorio.

### 5.7. Parámetros técnicos del firmware

| Parámetro | Valor configurado | Referencia |
| --- | --- | --- |
| ESP-IDF | 5.3.1 | [Guía del firmware](docs/firmware.md) |
| Firmware | 0.4.0 | [version.txt](version.txt) |
| Muestreo de la IMU y el FSR | 20 ms | [Kconfig](main/Kconfig.projbuild) |
| Telemetría de marcha | Cada 30 s | [Kconfig](main/Kconfig.projbuild) |
| Pulsación larga del SOS / AUX | 1 s / 3 s | [Kconfig](main/Kconfig.projbuild) |
| Reenvío y duración del SOS | Cada 30 s, durante 5 min | [Kconfig](main/Kconfig.projbuild) |
| Prueba de agarre | 5 s | [Kconfig](main/Kconfig.projbuild) |
| *Deep sleep* | Tras 120 s sin movimiento | [Kconfig](main/Kconfig.projbuild) |
| Umbral de movimiento para despertar | 100 mg | [Kconfig](main/Kconfig.projbuild) |
| Cola sin conexión | 8 mensajes de hasta 480 bytes | [marcha_outbox.h](components/marcha_outbox/include/marcha_outbox.h) |
| Alarmas programadas | Hasta 8, en NVS | [marcha_reminders.c](components/marcha_reminders/marcha_reminders.c) |
| Aviso sin confirmar | Máximo 600 s | [Kconfig](components/marcha_tests/Kconfig.projbuild) |
| Despertar antes de una alarma | 90 s más un 2 % del tiempo dormido | [marcha_remote.c](components/marcha_remote/marcha_remote.c) |
| Bus I²C | 400 kHz | [board_pins.h](components/board_pins/include/board_pins.h) |
| Servidor MQTT | `mqtts://mqtt.eu.thingsboard.cloud:8883` | [Kconfig](components/thingsboard/Kconfig.projbuild) |
| Fragmento OTA | 4096 bytes | [Kconfig](components/thingsboard/Kconfig.projbuild) |
| Particiones OTA | `ota_0` y `ota_1`, de 1920 KiB cada una | [Partitions.csv](Partitions.csv) |
| Hora | `pool.ntp.org`, hora peninsular española | [Kconfig](main/Kconfig.projbuild) |

## 6. Diseño electrónico y conexiones

### 6.1. Circuito esquemático

![Montaje de MARCHA en protoboard, hecho con Cirkit Designer](docs/img/esquema-cirkit.png)

**Herramienta:** Cirkit Designer IDE. Muestra el montaje del prototipo: la ESP32, la OLED, la IMU, el GPS, el FSR, los dos pulsadores, el zumbador y el motor de vibración con sus transistores BC337, resistencias y diodo sobre dos protoboards.

- **Bus I²C:** la OLED y la IMU comparten GPIO21 y GPIO22.
- **Zumbador y motor:** el ESP32 no los alimenta directamente. Cada uno se activa con un transistor BC337 que funciona como interruptor, con un diodo 1N4148 para proteger frente a la tensión inversa al apagar.
- **FSR:** forma un divisor de tensión con una resistencia de 10 kΩ, y el ADC lee la tensión del punto medio.

### 6.2. Pinout de conexiones

| Pin ESP32 | Componente | Pin periférico | Señal / función |
| --- | --- | --- | --- |
| GPIO21 | OLED e IMU | SDA | I²C: datos |
| GPIO22 | OLED e IMU | SCL | I²C: reloj |
| GPIO34 | IMU | INT1 | Movimiento: despierta del *deep sleep* (solo entrada, RTC) |
| GPIO39 | IMU | INT2 | Opcional, sin uso |
| GND | IMU | SA0 | Selecciona la dirección I²C |
| GPIO16 | GPS | TX | UART2, recepción en el ESP32 |
| GPIO17 | GPS | RX | UART2, transmisión desde el ESP32 |
| GPIO25 | GPS | EN | Nivel bajo: GPS apagado |
| GPIO36 | FSR402 | Punto medio del divisor | ADC1, canal 0 |
| GPIO33 | Pulsador SOS | Contacto a GND | Pull-up de 10 kΩ e interna. Despierta del *deep sleep* |
| GPIO32 | Pulsador AUX | Contacto a GND | Pull-up interna |
| GPIO19 | Zumbador | Base del BC337, a través de 1 kΩ | Nivel alto: suena |
| GPIO18 | Motor de vibración | Base del BC337, a través de 1 kΩ | Nivel alto: vibra |
| 3V3 | OLED, IMU, GPS (VIN), FSR, zumbador y motor | VCC | Alimentación |
| GND | Todos | GND | Masa común |

Cada base de transistor lleva además una resistencia de 10 kΩ a GND, para que no se activen durante el arranque.

### 6.3. Alimentación

El prototipo se alimenta con una batería externa por el micro-USB de la placa. Por eso **no se puede medir el nivel de batería** y no hay aviso de batería baja. Muchas baterías externas se apagan solas cuando el consumo baja mucho, como durante el *deep sleep*; si ocurre, la muleta ya no despierta.

## 7. Casos de uso y vídeos demostrativos

**🎬 Vídeo general del proyecto:** [MARCHA_SBC26M02.mp4](docs/video/MARCHA_SBC26M02.mp4) (2 min 3 s, vertical)

<a href="docs/video/MARCHA_SBC26M02.mp4"><img src="docs/img/video-portada.jpg" alt="Abrir el vídeo de MARCHA" width="240"></a>

| Minuto | Qué se ve |
| :---: | --- |
| 0:00 | Portada: proyecto, grupo y equipo |
| 0:06 | Caja trasera abierta con la electrónica |
| 0:12 | Muleta completa: pantalla OLED, botón auxiliar, sensor FSR y botón SOS |
| 0:28 | Pantalla OLED en funcionamiento y botón auxiliar |
| 0:40 | Sensor FSR y su lectura en el panel de ThingsBoard (presión y agarre máximo) |
| 1:00 | Botón SOS: el panel pasa a `sos = true`, evento `inicio` |
| 1:24 | Pantalla OLED, motor vibrador y zumbador; el panel muestra el SOS cancelado |
| 1:36 | Sensor GPS: posición del SOS en el mapa y satélites |
| 1:48 | Montaje por dentro del mango y de la caja |
| 1:58 | Agradecimientos |

| ID | Caso de uso | Acción del usuario o evento | Resultado esperado | Vídeo (MM:SS) |
| --- | --- | --- | --- | :---: |
| CU-01 | Configurar el Wi-Fi | Conectarse a la red `MARCHA-XXXX` y abrir `http://192.168.4.1` | Se guardan las credenciales y la muleta se reinicia | — |
| CU-02 | Registrar la marcha | Caminar con la muleta | Cada 30 s llegan a ThingsBoard los apoyos, la cadencia, las paradas y la carga | — |
| CU-03 | Consultar la evolución | Abrir el panel clínico de ThingsBoard | Se ven los valores actuales y su historia | 0:52 |
| CU-04 | Pedir ayuda (SOS) | Mantener SOS 1 s | 3 pitidos y 3 vibraciones; se envía la alarma con la posición GPS | 1:00 |
| CU-05 | Cancelar el SOS | Pulsar AUX | Termina la alarma y se informa a ThingsBoard | 1:30 |
| CU-06 | Prueba de agarre | Mantener AUX 3 s y apretar al oír el pitido | Se envía la fuerza máxima de 5 s | 0:40 |
| CU-07 | Consultar desde el móvil | Pedir los datos en la app MARCHA | El bot de Telegram devuelve la última telemetría | — |
| CU-08 | Ahorrar energía | Dejar la muleta quieta 120 s | Se duerme; despierta al moverla o al pulsar SOS | — |
| CU-09 | Actualizar el firmware | Asignar una versión nueva en ThingsBoard | La muleta la descarga, la verifica y se reinicia | — |
| CU-10 | Avisar al paciente | El cuidador envía un aviso con texto | Suena o vibra y el texto aparece en la OLED hasta mantener AUX 1 s | — |
| CU-11 | Recordatorio programado | Llega la hora de una alarma | Vibra y suena 3 s, aunque la muleta estuviera dormida | — |
| CU-12 | Test guiado a distancia | Se inicia un test de apoyos o velocidad | La muleta mide y publica `marcha_test_result` | — |

## 8. Evidencias sobre la implementación de los retos de la asignatura

| Funcionalidad | ¿Implementado? | Descripción / evidencia |
| --- | :---: | --- |
| Sensores | Sí | IMU, FSR402, GPS y dos pulsadores (CU-02, CU-04, CU-06) |
| Actuadores | Sí | Zumbador, motor de vibración y OLED (CU-04, CU-06) |
| Plataforma IoT | Sí | ThingsBoard Cloud por MQTT sobre TLS (CU-02) |
| ↳ Paneles de monitorización de datos | Sí | Panel clínico con 7 vistas (sección 8.2, CU-03) |
| ↳ Alarmas y reglas | Sí, fuera del firmware | El firmware envía `sos`; las alarmas, la línea base y las respuestas a Telegram se hacen con la cadena de reglas, que no está en el repositorio |
| Punto de acceso para configurar Wi-Fi y/u otros parámetros | Parcial | Configura el Wi-Fi; la zancada y los umbrales aún no (CU-01) |
| Telegram unidireccional | Por confirmar | Previsto mediante las reglas de ThingsBoard (`sos == true` y `${maps}` en el mensaje); la regla no está en el repositorio |
| Telegram bidireccional | Sí | La app consulta al bot `@Crutch_Smart_bot` (CU-07), y la muleta recibe avisos, alarmas y tests por RPC (CU-10 a CU-12). La cadena de reglas no está en el repositorio |
| Bluetooth | No | No se utiliza |
| Actualización remota de firmware (OTA) | Sí, desactivada por defecto | OTA por MQTT con verificación SHA-256 y vuelta atrás (CU-09) |
| Estrategias de ahorro de consumo | Sí | *Deep sleep*, despertar por movimiento, SOS o temporizador de alarma, GPS y OLED apagados (CU-08) |

### 8.0. Trazabilidad de los retos en el código fuente

| Funcionalidad | Implementación |
| --- | --- |
| Sensores | [IMU](components/imu/imu.c), [FSR](components/fsr/fsr.c), [GPS](components/gps/gps.c) y [NMEA](components/gps/nmea.c), [pulsadores](components/buttons/buttons.c) |
| Algoritmo de marcha | [gait.c](components/gait/gait.c) |
| Actuadores | [Zumbador y motor](components/actuators/actuators.c), [OLED](components/oled_display/oled_display.c) |
| Lógica y tareas | [sensor_hub.c](components/sensor_hub/sensor_hub.c), [main.c](main/main.c) |
| IoT | [Cliente MQTT](components/thingsboard/thingsboard_mqtt.c), [cola persistente](components/marcha_outbox/marcha_outbox.c), [órdenes por RPC](components/thingsboard/tb_control.c) |
| Access Point | [Gestor Wi-Fi](components/wifi_manager/wifi_manager.c), [portal](components/web_portal/web_portal.c), [NVS](components/config_store/config_store.c) |
| OTA | [Descarga por MQTT](components/thingsboard/thingsboard_ota.c), [escritura en flash](components/ota_update/ota_update.c), [particiones](Partitions.csv) |
| Ahorro de energía | [power_manager.c](components/power_manager/power_manager.c) |
| Hora | [time_sync.c](components/time_sync/time_sync.c) |
| Avisos, alarmas y tests | [marcha_remote](components/marcha_remote/marcha_remote.c), [avisos](components/avisos/avisos.c), [alarmas](components/marcha_reminders/marcha_reminders.c), [tests](components/marcha_tests/marcha_tests.c) |
| App y Telegram | [App MARCHA](docs/app/marcha-app.html) |

### 8.1. Punto de acceso y configuración

Sin credenciales guardadas, la muleta crea la red `MARCHA-XXXX` y muestra en la OLED su clave, generada al azar y guardada en NVS. El portal, en `http://192.168.4.1`, busca las redes cercanas y guarda la elegida. Si la red guardada no está disponible, el portal se abre de nuevo y la conexión se reintenta tras 300 s sin clientes.

Pendiente: captura del portal en el móvil.

### 8.2. Plataforma IoT: paneles y reglas

![Portada del panel de ThingsBoard](docs/img/thingsboard-portada.png)

El panel clínico tiene siete vistas: resumen clínico, marcha y movilidad, apoyo y empuñadura, localización, incidencias y alarmas, estado del dispositivo y pruebas.

**Telemetría de marcha (cada 30 s).** Si la hora está sincronizada, cada mensaje lleva su fecha (`ts`), también los que esperaron en la cola. Las métricas sin datos no se envían, para no estropear las medias ni las gráficas.

| Clave | Significado |
| --- | --- |
| `apoyos`, `apoyos_marcha`, `apoyos_total` | Apoyos en la ventana, dentro de tramos de marcha y acumulados |
| `t_marcha_s`, `paradas`, `tramo_max_s` | Tiempo caminando, tramos terminados y tramo más largo |
| `cadencia_apm`, `intervalo_ms`, `variab_pct` | Apoyos por minuto, intervalo medio y su variabilidad |
| `carga_media_pct`, `carga_max_pct` | Carga en la empuñadura (solo con el FSR calibrado) |
| `activo_s`, `acc_g`, `gyro_dps`, `fsr_mv`, `carga_pct` | Actividad y últimas lecturas |

**SOS:** `{"sos":true,"sos_evento":"inicio|posicion|repetido","gps_valido":…,"lat":…,"lon":…,"maps":"https://maps.google.com/?q=…"}`. Al terminar se envía `{"sos":false,"sos_evento":"cancelado|tiempo"}`.

**Prueba de agarre:** `agarre_max_mv` y `agarre_max_pct`.

**Atributos al conectar:** versión, chip de la IMU, estado del FSR y del GPS, causa del arranque, número de despertares y configuración de energía y telemetría.

La lista completa está en la [guía del firmware](docs/firmware.md#datos-en-thingsboard). Pendiente: captura de la cadena de reglas y exportación del panel en JSON.

### 8.3. Telegram y app MARCHA

| Inicio | Telemetría | Pruebas | Configuración |
| --- | --- | --- | --- |
| <img src="docs/img/app-inicio.png" alt="Inicio de la app" width="190"> | <img src="docs/img/app-telemetria.png" alt="Telemetría protegida" width="190"> | <img src="docs/img/app-test.png" alt="Pruebas" width="190"> | <img src="docs/img/app-ajustes.png" alt="Configuración" width="190"> |

La [app MARCHA](docs/app/marcha-app.html) es una página web para el cuidador, también publicada en [juanakinhub.github.io/marcha-app](https://juanakinhub.github.io/marcha-app). Inicia sesión en Telegram desde el navegador y habla con el bot **@Crutch_Smart_bot**:

1. La app envía `/sc {"id":…,"op":"status","access":…}` con el código de acceso MARCHA.
2. La integración de ThingsBoard con Telegram y la cadena de reglas procesan la petición.
3. La respuesta llega como `SC_REPLY {…}`. Si tarda más de 25 s, la app avisa.

La app también gestiona recordatorios y preferencias (intensidad de vibración y zumbador) y los guarda en ThingsBoard (`op: "settings"`). Desde la versión 0.4.0, el firmware usa los mismos métodos RPC y atributos que la app, así que los avisos, alarmas, tests e intensidades llegan a la muleta (sección 5.5).

> **Seguridad:** el `API_ID` y el `API_HASH` de Telegram se han quitado de la copia del repositorio. Para usar la app hay que poner los vuestros, de [my.telegram.org](https://my.telegram.org), en una copia local. La contraseña de la pantalla de telemetría es solo un bloqueo visual para la exposición.

### 8.4. Actualización remota del firmware (OTA)

| Característica | Implementación |
| --- | --- |
| Plataforma de alojamiento del binario | ThingsBoard (paquetes OTA) |
| URL o repositorio del firmware | Paquete asignado al dispositivo o a su perfil en ThingsBoard |
| Protocolo de descarga | MQTT, por fragmentos de 4096 bytes |
| Actualización automática periódica | No |
| Actualización automática por evento | Sí: al conectar y al cambiar el firmware asignado |
| Actualización manual por el usuario | Sí, desde ThingsBoard |
| Mecanismo de activación manual | Asignar el paquete en ThingsBoard |
| Control de versiones | `mayor.menor.parche`; solo se aceptan versiones posteriores |

**Política de actualización:** la OTA está desactivada por defecto (`menuconfig` → *ThingsBoard* → `TB_OTA_ENABLE`). Al activarla, la muleta comprueba que el título del paquete sea `MARCHA` y que la versión sea posterior. Después graba la imagen en la partición libre, verifica el SHA-256 y se reinicia. Informa del progreso con la telemetría `fw_state`. Si el firmware nuevo no consigue conectar con ThingsBoard, el cargador vuelve al anterior en el siguiente reinicio.

- [Implementación de la actualización OTA](components/thingsboard/thingsboard_ota.c)
- Vídeo demostrativo: *pendiente*

> El nombre del proyecto pasó de `SmartCrutch` a `MARCHA`. Un firmware antiguo rechaza por OTA una imagen con otro nombre, así que la primera instalación de esta versión debe hacerse por USB.

### 8.5. Política de ahorro energético

Tras **120 s sin movimiento**, la muleta guarda la ventana de datos en curso, intenta vaciar la cola, apaga el GPS y la OLED, activa la detección de movimiento de la IMU y entra en *deep sleep*. Despierta al **moverla** (INT1 → GPIO34) o al **pulsar SOS** (GPIO33). No se duerme durante un SOS, durante una prueba de agarre o con un botón pulsado. El GPS solo se enciende durante un SOS. Para hacer pruebas en la mesa, el *deep sleep* se puede desactivar en `menuconfig` → *MARCHA - Energia*.

**Con alarmas programadas**, la muleta también despierta sola antes de la siguiente, con 90 s de margen más un 2 % del tiempo dormido, porque el reloj interno se desvía. No se duerme si falta menos de 3 min para una alarma, durante un test remoto ni en los 10 min siguientes a un aviso sin confirmar.

Al despertar con el SOS, el arranque tarda un poco, así que hay que mantener el botón unos 1,5 s.

## 9. Pruebas realizadas

| Prueba | Resultado |
| --- | --- |
| Algoritmo de marcha en el PC ([test/host](test/host)) | 36 de 36 comprobaciones correctas |
| Motor de tests remotos en el PC | Correcto: duración, pausa, cancelación, contador, límites y exclusividad |
| Órdenes RPC, avisos y alarmas en el PC | Incluidas en [test_rpc.c](test/host/test_rpc.c); necesitan el cJSON de ESP-IDF (`IDF_PATH`) |
| Pulsadores, IMU y FSR en el banco de pruebas | Funcionan. La IMU responde en 0x1C |
| SOS de extremo a extremo | El mensaje llega a ThingsBoard |
| GPS en interior | Llega a obtener posición, pero con pocos satélites y poca precisión (HDOP alto) |
| FSR al apoyarse | Funciona, pero con 10 kΩ se satura: unos 2,7 V con un apoyo normal y 3,1 V apretando fuerte |
| Ajuste de los umbrales de marcha caminando | Pendiente |
| Despertar del *deep sleep* con la batería externa | Pendiente |
| Medida de consumo y autonomía | Pendiente |

## 10. Limitaciones y aspectos de mejora

| Limitación / mejora | Impacto | Mejora propuesta |
| --- | --- | --- |
| Sin batería integrada | No se mide la carga ni hay aviso de batería baja | Batería LiPo con divisor de tensión al ADC |
| Batería externa que se apaga con poco consumo | La muleta puede no despertar | Batería integrada o carga mínima de mantenimiento |
| Sin conexión móvil | El SOS solo sale con Wi-Fi | Módulo GSM/LTE |
| IMU sin giroscopio (MMA845x) | No se mide el giro de la muleta en cada paso | IMU con giroscopio, como el MPU-6050 |
| Sin detección de caídas | Hay que pulsar el SOS | Detectarlas con la IMU |
| Muleta dormida sin Wi-Fi | Un aviso enviado mientras duerme caduca | Guardar los avisos pendientes en ThingsBoard y reenviarlos al conectar |
| Test de fuerza desactivado | Responde en newtons y el FSR solo mide un porcentaje | Medir con una báscula a cuántos newtons equivale el 100 % y ponerlo en `menuconfig` |
| Intensidades sin niveles intermedios | El zumbador y el motor solo se encienden o se apagan | Controlarlos por PWM |
| Portal limitado al Wi-Fi | La zancada y los umbrales no se configuran | Ampliar el formulario del portal |
| FSR saturado con 10 kΩ | Menos resolución con apoyos fuertes | Resistencia de 2,2 kΩ, disco rígido sobre el sensor y recalibrar en la muleta |
| Umbrales sin ajustar | Posibles errores al contar apoyos | Ajustarlos con registros reales |
| Cola en RAM RTC | Se pierde al quitar la alimentación | Guardar los mensajes urgentes en flash |
| Sin validación clínica | No sirve todavía para decisiones médicas | Estudio con pacientes y profesionales del centro colaborador |

## 11. Coste y dedicación reales

### 11.1. Coste en materiales

Precios de referencia de cada componente en tiendas reales, con IVA, consultados el 21 de diciembre de 2026. No son los importes pagados por el grupo.

| Componente | Cantidad | Precio unitario | Importe | Tienda de referencia |
| --- | ---: | ---: | ---: | --- |
| ESP32 NodeMCU (Dev Kit C V2, CP2102) | 1 | 10,99 € | 10,99 € | [AZ-Delivery](https://www.az-delivery.de/en/collections/alle-produkte/products/esp32-developmentboard) |
| GPS Adafruit 746 (MTK3339) | 1 | 59,77 € | 59,77 € | [Electrónica Embajadores](https://www.electronicaembajadores.com/es/Productos/Detalle/LCGP005/modulos-electronicos/modulos-gnss-gps-glonass-galileo-beidou/adafruit-mtk3339-modulo-gps-ultimate-746/) |
| FSR402 (SEN-09375) | 1 | 9,17 € | 9,17 € | [Electrónica Embajadores](https://www.electronicaembajadores.com/es/Productos/Detalle/SSFR100/sensores/sensores-de-fuerza/sen-09375-fsr402-sensor-de-fuerza-resistivo-circular-fsr-1696/) |
| Pulsador C&K KS11R23CQD (IT5110RO) | 2 | 3,99 € | 7,98 € | [Electrónica Embajadores](https://www.electronicaembajadores.com/en/Productos/Detalle/IT5110RO/switches-switches-pushbuttons/pcb-push-buttons/ck-1-no-printed-circuit-board-push-button-switch-red-ks11r23cqd/) |
| Zumbador electromecánico de 3 V (ZBELA03) | 1 | 3,61 € | 3,61 € | [Electrónica Embajadores](https://www.electronicaembajadores.com/en/Productos/Detalle/ZBELA03/buzzers/mechanical-buzzers/mechanical-buzzer-3-vdc-with-wires) |
| Motor de vibración de 3 V (MM00VBR) | 1 | 4,30 € | 4,30 € | [Electrónica Embajadores](https://www.electronicaembajadores.com/es/Productos/Detalle/MM00VBR/motores-servomotores-actuadores-lineales/motores-en-miniatura/motor-miniatura-3-v-vibrador-12-000-2-500-rpm/) |
| **Subtotal en euros** | | | **95,82 €** | |
| OLED 1,3" 128×64 I²C (módulo equivalente) | 1 | 5,45 USD | 5,45 USD | [BuyDisplay ER-OLEDM013-1W-I2C](https://www.buydisplay.com/i2c-white-1-3-inch-oled-display-module-128x64-arduino-raspberry-pi) |

Sin precio de referencia: la IMU (el chip está por confirmar), la pila CR1220, los transistores, diodos, resistencias y el condensador, la batería externa y la muleta. La OLED que usa el grupo (OEL9M1050) no aparece a la venta en las tiendas consultadas, así que figura un módulo equivalente.

### 11.2. Horas de trabajo estimadas (horas-persona)

| Actividad | Alvaro | Juan Manuel | Luis | Yzan | Total (h) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Anteproyecto y selección de hardware | 5 | 5 | 5 | 5 | 20 |
| Diseño 3D y montaje | 20 | 7 | 4 | 15 | 46 |
| Firmware de sensores y actuadores | 20 | 13 | 9 | 23 | 65 |
| Conectividad, ThingsBoard y OTA | 10 | 15 | 25 | 6 | 56 |
| Telegram y app | 5 | 18 | 11 | 8 | 42 |
| Pruebas, documentación y presentación | 17 | 14 | 15 | 17 | 63 |
| *Total* | *77* | *72* | *69* | *74* | *292* |

## 12. Versiones de software y puesta en marcha

| Software | Versión / uso |
| --- | --- |
| ESP-IDF | 5.3.1 (CMake y FreeRTOS) |
| ESP-MQTT, cJSON y mbedTLS | Incluidas en ESP-IDF |
| Controlador SSD1306 | [components/ssd1306](components/ssd1306) |
| ThingsBoard Cloud | Plataforma IoT (servidor europeo) |
| Telegram | Bot `@Crutch_Smart_bot` e integración de ThingsBoard |

```bash
git clone https://github.com/yzanmrtnzmnzn/MARCHA.git
cd MARCHA
idf.py set-target esp32
idf.py menuconfig          # ThingsBoard -> access token del dispositivo (obligatorio)
idf.py build flash monitor
```

El token se guarda en `sdkconfig`, que está excluido del repositorio. **No lo publiques.**

Pruebas en el PC, sin placa:

```bash
cd test/host && make
```

Más detalle en la [guía del firmware](docs/firmware.md). La [presentación 3D](docs/presentacion/MARCHA_presentacion_3D.html) se abre en el navegador sin conexión.

## 13. Estructura del repositorio

```
MARCHA/
├── main/                      Arranque (main.c) y menús de configuración (Kconfig)
├── components/                Un componente de ESP-IDF por módulo
│   ├── board_pins, i2c_bus    Mapa de pines y bus I²C compartido
│   ├── imu, fsr, gps, buttons Sensores y pulsadores
│   ├── actuators, oled_display, ssd1306   Zumbador, motor y pantalla
│   ├── gait                   Algoritmo de marcha
│   ├── sensor_hub             Lógica de la muleta y tareas de FreeRTOS
│   ├── marcha_outbox          Cola de mensajes en memoria RTC
│   ├── marcha_remote          Avisos, alarmas y tests remotos
│   ├── avisos, marcha_reminders, marcha_tests   Lógica de avisos, alarmas y tests
│   ├── thingsboard, ota_update                  MQTT, RPC y OTA
│   ├── wifi_manager, web_portal, config_store   Wi-Fi, portal y NVS
│   ├── power_manager, time_sync                 Deep sleep y hora SNTP
│   └── app_events             Eventos internos para la pantalla
├── test/host/                 Pruebas en el PC: marcha, tests remotos, RPC y alarmas
├── docs/
│   ├── firmware.md            Guía del firmware
│   ├── video/                 Vídeo del proyecto
│   ├── STL/                   Piezas impresas en 3D y logo
│   ├── app/                   App MARCHA (sin credenciales de Telegram)
│   ├── presentacion/          Presentación 3D
│   ├── diagramas/             Fuentes de los diagramas SysML (Graphviz)
│   └── img/                   Fotos, capturas y diagramas de esta memoria
├── CMakeLists.txt, version.txt
├── Partitions.csv             Tabla de particiones con dos ranuras OTA
└── sdkconfig.defaults         Configuración base, sin secretos
```

## Agradecimientos

A Bernardo Tabuenca Archilla, a Vicente Ángel García Alcántara, a Desiré, a Paola y al Centro de Esclerosis Múltiple de la Comunidad de Madrid - Alicia Koplowitz.
