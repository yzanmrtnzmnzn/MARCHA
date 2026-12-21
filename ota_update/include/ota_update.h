/*
 * ota_update.h
 *
 *  Created on: 26 oct 2026
 *      Author: Juanakin01
 *
 * Escritura de una imagen de firmware nueva en la particion OTA libre.
 * Este componente NO usa la red: los datos le llegan por MQTT desde ThingsBoard
 * (componente thingsboard, API de firmware de ThingsBoard). Aqui solo se graba la
 * imagen, se comprueba que es de este proyecto y posterior, y se verifica su SHA-256.
 */

#ifndef COMPONENTS_OTA_UPDATE_INCLUDE_OTA_UPDATE_H_
#define COMPONENTS_OTA_UPDATE_INCLUDE_OTA_UPDATE_H_

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

/* true si la version remota (mayor.menor.parche) es posterior a la local. */
bool ota_update_is_newer_version(const char *remote, const char *local);

/* Prepara la particion OTA libre para recibir una imagen de image_size bytes. */
esp_err_t ota_update_begin(size_t image_size);

/* Escribe el siguiente trozo de la imagen, en orden. En cuanto llega la cabecera se
   comprueba que la imagen es de este proyecto y de una version posterior a la instalada
   (ESP_ERR_INVALID_VERSION si no lo es). */
esp_err_t ota_update_write(const void *data, size_t len);

/* Comprueba que se ha recibido la imagen completa y que su SHA-256 coincide con
   sha256_hex (64 caracteres hexadecimales, el fw_checksum de ThingsBoard). */
esp_err_t ota_update_verify(const char *sha256_hex);

/* Valida la imagen grabada y la deja como particion de arranque (no reinicia). */
esp_err_t ota_update_apply(void);

/* Cancela una actualizacion a medias. Se puede llamar aunque no haya ninguna. */
void ota_update_abort(void);

/* Confirma el firmware en ejecucion si acaba de instalarse por OTA (cancela el rollback).
   Llamar cuando se haya comprobado que funciona. Devuelve true solo si habia un firmware
   nuevo pendiente de confirmar y se ha confirmado. */
bool ota_mark_app_valid(void);

#endif /* COMPONENTS_OTA_UPDATE_INCLUDE_OTA_UPDATE_H_ */
