#pragma once
/* Habilitar exclusivamente en el banco de pruebas, no en la ESP32 con sensores provisionales. */
#ifdef HOST_SIMULATED_HARDWARE
#define CONFIG_MARCHA_TEST_FORCE_READY 1
#define CONFIG_MARCHA_TEST_MOTION_READY 1
#define CONFIG_MARCHA_REMOTE_ALERT_OUTPUTS_READY 1
#endif
