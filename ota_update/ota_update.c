#include "ota_update.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "mbedtls/sha256.h"

static const char *TAG = "OTA";

/* La descripcion de la aplicacion (esp_app_desc_t) va justo despues de la cabecera de la
   imagen y de la del primer segmento: es lo mismo que lee esp_https_ota_get_img_desc(). */
#define APP_DESC_OFFSET (sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t))
#define HEADER_BYTES    (APP_DESC_OFFSET + sizeof(esp_app_desc_t))

static bool s_active = false;
static esp_ota_handle_t s_handle = 0;
static const esp_partition_t *s_partition = NULL;
static mbedtls_sha256_context s_sha;
static size_t s_expected = 0;
static size_t s_written = 0;
static uint8_t s_header[HEADER_BYTES];
static size_t s_header_len = 0;
static bool s_header_checked = false;


/* Acepta versiones numericas con formato mayor.menor.parche. */
static bool parse_version(const char *text,
                          unsigned int *major,
                          unsigned int *minor,
                          unsigned int *patch)
{
    char extra;

    return text != NULL &&
           sscanf(text, "%u.%u.%u%c", major, minor, patch, &extra) == 3;
}


bool ota_update_is_newer_version(const char *remote, const char *local)
{
    unsigned int r_major, r_minor, r_patch;
    unsigned int l_major, l_minor, l_patch;

    if (!parse_version(remote, &r_major, &r_minor, &r_patch) ||
        !parse_version(local, &l_major, &l_minor, &l_patch)) {
        ESP_LOGE(TAG, "Formato de version incorrecto");
        return false;
    }

    if (r_major != l_major) {
        return r_major > l_major;
    }

    if (r_minor != l_minor) {
        return r_minor > l_minor;
    }

    return r_patch > l_patch;
}


esp_err_t ota_update_begin(size_t image_size)
{
    if (s_active) {
        return ESP_ERR_INVALID_STATE;
    }

    s_partition = esp_ota_get_next_update_partition(NULL);

    if (s_partition == NULL) {
        ESP_LOGE(TAG, "No hay particion OTA libre");
        return ESP_ERR_NOT_FOUND;
    }

    if (image_size <= HEADER_BYTES || image_size > s_partition->size) {
        ESP_LOGE(TAG, "Tamano de imagen no valido: %u bytes (particion de %u)",
                 (unsigned)image_size, (unsigned)s_partition->size);
        return ESP_ERR_INVALID_SIZE;
    }

    /* Borrado progresivo: cada sector se borra al escribir en el, en vez de borrar
       toda la particion de golpe al empezar. */
    esp_err_t err = esp_ota_begin(s_partition, OTA_WITH_SEQUENTIAL_WRITES, &s_handle);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin: %s", esp_err_to_name(err));
        return err;
    }

    mbedtls_sha256_init(&s_sha);
    mbedtls_sha256_starts(&s_sha, 0);   // 0 = SHA-256 (no SHA-224)

    s_expected = image_size;
    s_written = 0;
    s_header_len = 0;
    s_header_checked = false;
    s_active = true;

    ESP_LOGI(TAG, "Escribiendo %u bytes en la particion %s",
             (unsigned)image_size, s_partition->label);
    return ESP_OK;
}


/* Comprueba que la imagen es de ESTE proyecto y realmente mas nueva
   (evita instalar otro firmware o una version anterior). */
static esp_err_t check_header(void)
{
    esp_app_desc_t new_app;
    memcpy(&new_app, &s_header[APP_DESC_OFFSET], sizeof(new_app));

    if (new_app.magic_word != ESP_APP_DESC_MAGIC_WORD) {
        ESP_LOGE(TAG, "La imagen recibida no es un firmware de ESP-IDF");
        return ESP_ERR_INVALID_VERSION;
    }

    const esp_app_desc_t *current_app = esp_app_get_description();

    ESP_LOGI(TAG, "Imagen recibida: %s %s", new_app.project_name, new_app.version);

    if (strcmp(new_app.project_name, current_app->project_name) != 0 ||
        !ota_update_is_newer_version(new_app.version, current_app->version)) {
        ESP_LOGE(TAG, "La imagen no corresponde a este proyecto o no es posterior");
        return ESP_ERR_INVALID_VERSION;
    }

    return ESP_OK;
}


esp_err_t ota_update_write(const void *data, size_t len)
{
    if (!s_active) {
        return ESP_ERR_INVALID_STATE;
    }

    if (len == 0) {
        return ESP_OK;
    }

    if (data == NULL || len > s_expected - s_written) {
        ESP_LOGE(TAG, "Se han recibido mas datos de los anunciados");
        return ESP_ERR_INVALID_SIZE;
    }

    if (!s_header_checked) {
        size_t copy = HEADER_BYTES - s_header_len;
        if (copy > len) {
            copy = len;
        }
        memcpy(s_header + s_header_len, data, copy);
        s_header_len += copy;

        if (s_header_len == HEADER_BYTES) {
            esp_err_t err = check_header();
            if (err != ESP_OK) {
                return err;
            }
            s_header_checked = true;
        }
    }

    esp_err_t err = esp_ota_write(s_handle, data, len);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_write: %s", esp_err_to_name(err));
        return err;
    }

    mbedtls_sha256_update(&s_sha, data, len);
    s_written += len;
    return ESP_OK;
}


esp_err_t ota_update_verify(const char *sha256_hex)
{
    if (!s_active) {
        return ESP_ERR_INVALID_STATE;
    }

    if (s_written != s_expected) {
        ESP_LOGE(TAG, "Imagen incompleta: %u de %u bytes",
                 (unsigned)s_written, (unsigned)s_expected);
        return ESP_ERR_INVALID_SIZE;
    }

    if (sha256_hex == NULL || strlen(sha256_hex) != 64) {
        ESP_LOGE(TAG, "Checksum SHA-256 no valido");
        return ESP_ERR_INVALID_ARG;
    }

    uint8_t digest[32];
    char digest_hex[65];

    mbedtls_sha256_finish(&s_sha, digest);
    for (size_t i = 0; i < sizeof(digest); i++) {
        snprintf(&digest_hex[2 * i], 3, "%02x", digest[i]);
    }

    if (strcasecmp(digest_hex, sha256_hex) != 0) {
        ESP_LOGE(TAG, "SHA-256 distinto. Calculado %s, esperado %s", digest_hex, sha256_hex);
        return ESP_ERR_INVALID_CRC;
    }

    ESP_LOGI(TAG, "SHA-256 correcto");
    return ESP_OK;
}


esp_err_t ota_update_apply(void)
{
    if (!s_active) {
        return ESP_ERR_INVALID_STATE;
    }

    /* esp_ota_end comprueba ademas que la imagen grabada es valida */
    esp_err_t err = esp_ota_end(s_handle);
    mbedtls_sha256_free(&s_sha);
    s_active = false;

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_ota_set_boot_partition(s_partition);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "Firmware nuevo listo en %s: se usara en el proximo arranque",
             s_partition->label);
    return ESP_OK;
}


void ota_update_abort(void)
{
    if (!s_active) {
        return;
    }

    esp_ota_abort(s_handle);
    mbedtls_sha256_free(&s_sha);
    s_active = false;
    ESP_LOGW(TAG, "Actualizacion cancelada");
}


bool ota_mark_app_valid(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state;

    /* Solo tras una OTA la imagen esta pendiente de verificar (rollback activado). */
    if (esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {

        if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
            ESP_LOGI(TAG, "Firmware nuevo confirmado: se cancela el rollback");
            return true;
        }
    }

    return false;
}
