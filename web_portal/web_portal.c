#include "web_portal.h"
#include <ctype.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_http_server.h"
#include "config_store.h"

static const char *TAG = "web_portal";

#define PORTAL_MAX_APS     20     
#define PORTAL_BODY_MAX    640   
#define PORTAL_RAW_MAX     200   
#define PORTAL_TASK_STACK  8192

static void url_decode(char *s)
{
    char *out = s;
    while (*s) {
        if (*s == '+') {
            *out++ = ' ';
            s++;
        } else if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
            char hex[3] = { s[1], s[2], '\0' };
            *out++ = (char)strtol(hex, NULL, 16);
            s += 3;
        } else {
            *out++ = *s++;
        }
    }
    *out = '\0';
}

static void html_escape(const char *in, char *out, size_t out_len)
{
    size_t pos = 0;
    for (; *in != '\0'; in++) {
        const char *rep = NULL;
        switch (*in) {
        case '&':  rep = "&amp;";  break;
        case '<':  rep = "&lt;";   break;
        case '>':  rep = "&gt;";   break;
        case '"':  rep = "&quot;"; break;
        case '\'': rep = "&#39;";  break;
        default:   break;
        }
        size_t need = rep ? strlen(rep) : 1;
        if (pos + need >= out_len) {
            break;
        }
        if (rep) {
            memcpy(out + pos, rep, need);
        } else {
            out[pos] = *in;
        }
        pos += need;
    }
    out[pos] = '\0';
}

static bool form_get(const char *body, const char *key, char *out, size_t out_len)
{
    char raw[PORTAL_RAW_MAX];
    out[0] = '\0';
    esp_err_t err = httpd_query_key_value(body, key, raw, sizeof(raw));
    if (err == ESP_ERR_NOT_FOUND) {
        return true;   // Campo ausente = vacio
    }
    if (err != ESP_OK) {
        return false;
    }
    url_decode(raw);
    if (strlen(raw) >= out_len) {
        return false;
    }
    strlcpy(out, raw, out_len);
    return true;
}

static bool has_control_chars(const char *s)
{
    for (; *s != '\0'; s++) {
        if (iscntrl((unsigned char)*s)) {
            return true;
        }
    }
    return false;
}

static esp_err_t root_get_handler(httpd_req_t *req)
{
    uint16_t ap_count = 0;
    wifi_ap_record_t *ap_list = NULL;

    wifi_scan_config_t scan_config = { 0 };
    if (esp_wifi_scan_start(&scan_config, true) == ESP_OK) {
        esp_wifi_scan_get_ap_num(&ap_count);
        if (ap_count > PORTAL_MAX_APS) {
            ap_count = PORTAL_MAX_APS;
        }
        ap_list = (ap_count > 0) ? calloc(ap_count, sizeof(wifi_ap_record_t)) : NULL;
        if (ap_list == NULL || esp_wifi_scan_get_ap_records(&ap_count, ap_list) != ESP_OK) {
            ap_count = 0;
        }
        esp_wifi_clear_ap_list();
    } else {
        ESP_LOGW(TAG, "No se pudo escanear las redes WiFi");
    }

    httpd_resp_set_type(req, "text/html");
    httpd_resp_sendstr_chunk(req,
            "<html><head><meta name='viewport' content='width=device-width, initial-scale=1'></head>"
            "<body><h1>MARCHA - Configuracion</h1>"
            "<form action='/save' method='post'>"
            "Red: <select name='ssid'>");

    char ssid_html[6 * 32 + 1];
    char option[2 * sizeof(ssid_html) + 64];
    int shown = 0;
    for (int i = 0; i < ap_count; i++) {
        if (ap_list[i].ssid[0] == '\0') {
            continue;   
        }
        html_escape((const char *)ap_list[i].ssid, ssid_html, sizeof(ssid_html));
        snprintf(option, sizeof(option), "<option value='%s'>%s (%d dBm)</option>",
                 ssid_html, ssid_html, ap_list[i].rssi);
        httpd_resp_sendstr_chunk(req, option);
        shown++;
    }
    free(ap_list);
    if (shown == 0) {
        httpd_resp_sendstr_chunk(req, "<option value=''>-- sin redes, recarga la pagina --</option>");
    }

    httpd_resp_sendstr_chunk(req,
            "</select><br>"
            "Contrasena: <input type='password' name='pwd' maxlength='64'><br>"
            "<input type='submit' value='Guardar'>"
            "</form></body></html>");
    httpd_resp_sendstr_chunk(req, NULL);
    return ESP_OK;
}

static esp_err_t save_post_handler(httpd_req_t *req)
{
    char buf[PORTAL_BODY_MAX];
    int received = 0;
    if (req->content_len <= 0 || req->content_len >= sizeof(buf)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Peticion invalida");
        return ESP_FAIL;
    }
    while (received < req->content_len) {
        int ret = httpd_req_recv(req, buf + received, req->content_len - received);
        if (ret == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (ret <= 0) {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Error leyendo la peticion");
            return ESP_FAIL;
        }
        received += ret;
    }
    buf[received] = '\0';

    char ssid[CFG_SSID_MAX_LEN]   = { 0 };
    char pwd[CFG_PASS_MAX_LEN]    = { 0 };
    if (!form_get(buf, "ssid", ssid, sizeof(ssid)) ||
        !form_get(buf, "pwd", pwd, sizeof(pwd)) ||
        has_control_chars(ssid) || has_control_chars(pwd)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Algun campo es demasiado largo o no es valido");
        return ESP_FAIL;
    }

    if (strlen(ssid) == 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Debes seleccionar una red valida");
        return ESP_FAIL;
    }
    
    if (strlen(pwd) > 0 && strlen(pwd) < 8) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "La contrasena debe tener al menos 8 caracteres");
        return ESP_FAIL;
    }
    if (config_store_save(ssid, pwd) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No se pudo guardar la configuracion");
        return ESP_FAIL;
    }

    httpd_resp_send(req, "Guardado. El dispositivo se reinicia para conectarse.", HTTPD_RESP_USE_STRLEN);
    ESP_LOGI(TAG, "Credenciales recibidas para SSID '%s'. Reiniciando...", ssid);
    vTaskDelay(pdMS_TO_TICKS(3000));
    esp_restart();
    return ESP_OK;
}

static esp_err_t not_found_handler(httpd_req_t *req, httpd_err_code_t err)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

esp_err_t web_portal_start(void)
{
    httpd_handle_t server = NULL;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.lru_purge_enable = true;
    config.stack_size = PORTAL_TASK_STACK;

    esp_err_t err = httpd_start(&server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "No se pudo iniciar el servidor web");
        return err;
    }

    httpd_uri_t root_uri = { .uri = "/",     .method = HTTP_GET,  .handler = root_get_handler };
    httpd_uri_t save_uri = { .uri = "/save", .method = HTTP_POST, .handler = save_post_handler };
    httpd_register_uri_handler(server, &root_uri);
    httpd_register_uri_handler(server, &save_uri);
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, not_found_handler);

    ESP_LOGI(TAG, "Servidor web de configuracion iniciado");
    return ESP_OK;
}
