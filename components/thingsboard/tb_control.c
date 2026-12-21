#include "tb_control.h"
#include <string.h>
#include "cJSON.h"

// MQTT entrega bytes sin terminador. Rechazar tambien basura tras el objeto JSON.
static cJSON *interpretar_objeto(const char *datos, size_t longitud)
{
    const char *fin = NULL;
    cJSON *raiz = cJSON_ParseWithLengthOpts(datos, longitud, &fin, false);
    if (!raiz) {
        return NULL;
    }
    while (fin < datos + longitud && (*fin == ' ' || *fin == '\t' || *fin == '\r' || *fin == '\n')) {
        fin++;
    }
    if (fin != datos + longitud || !cJSON_IsObject(raiz)) {
        cJSON_Delete(raiz);
        return NULL;
    }
    return raiz;
}

static bool extraer_texto(const cJSON *objeto, const char *clave, orden_tb_t *salida)
{
    const cJSON *elemento = cJSON_GetObjectItemCaseSensitive(objeto, clave);
    if (!elemento) {
        return true;
    }
    if (!cJSON_IsString(elemento) || strlen(elemento->valuestring) > TB_BYTES_TEXTO) {
        return false;
    }
    salida->tiene_texto = true;
    strcpy(salida->texto, elemento->valuestring);
    return true;
}

static bool extraer_porcentaje(const cJSON *objeto, const char *clave, int *salida)
{
    const cJSON *elemento = cJSON_GetObjectItemCaseSensitive(objeto, clave);
    if (!elemento) {
        *salida = -1;
        return true;
    }
    if (!cJSON_IsNumber(elemento) || elemento->valuedouble != elemento->valueint ||
        elemento->valueint < 0 || elemento->valueint > 100) {
        return false;
    }
    *salida = elemento->valueint;
    return true;
}

bool tb_interpretar_ajustes(const char *datos, size_t longitud, bool inicial, orden_tb_t *salida)
{
    *salida = (orden_tb_t){.tipo = inicial ? TB_AJUSTES_INICIALES : TB_AJUSTES};
    cJSON *raiz = interpretar_objeto(datos, longitud);
    const cJSON *objeto = inicial ? cJSON_GetObjectItemCaseSensitive(raiz, "shared") : raiz;
    bool valida =
        cJSON_IsObject(objeto) &&
        extraer_porcentaje(objeto, "intensidad_zumbador", &salida->intensidad_zumbador) &&
        extraer_porcentaje(objeto, "intensidad_vibrador", &salida->intensidad_vibrador) &&
        extraer_texto(objeto, "texto_oled", salida) &&
        (salida->tiene_texto || salida->intensidad_zumbador >= 0 || salida->intensidad_vibrador >= 0);
    cJSON_Delete(raiz);
    return valida;
}

static bool interpretar_aviso(const cJSON *parametros, orden_tb_t *salida)
{
    const cJSON *zumbador = cJSON_GetObjectItemCaseSensitive(parametros, "zumbador");
    const cJSON *vibrador = cJSON_GetObjectItemCaseSensitive(parametros, "vibrador");
    if (!cJSON_IsObject(parametros) || (zumbador && !cJSON_IsBool(zumbador)) ||
        (vibrador && !cJSON_IsBool(vibrador))) {
        return false;
    }
    salida->tipo = TB_AVISO;
    salida->zumbador = cJSON_IsTrue(zumbador);
    salida->vibrador = cJSON_IsTrue(vibrador);
    return extraer_texto(parametros, "texto", salida) &&
           (salida->zumbador || salida->vibrador || salida->texto[0] != '\0');
}

bool tb_interpretar_rpc(const char *datos, size_t longitud, orden_tb_t *salida)
{
    *salida = (orden_tb_t){0};
    cJSON *raiz = interpretar_objeto(datos, longitud);
    const cJSON *metodo = cJSON_GetObjectItemCaseSensitive(raiz, "method");
    bool valida = false;
    if (cJSON_IsString(metodo) && strcmp(metodo->valuestring, "aviso") == 0) {
        valida = interpretar_aviso(cJSON_GetObjectItemCaseSensitive(raiz, "params"), salida);
    } else if (cJSON_IsString(metodo) && strcmp(metodo->valuestring, "parar_aviso") == 0) {
        salida->tipo = TB_DETENER;
        valida = true;
    }
    cJSON_Delete(raiz);
    return valida;
}
