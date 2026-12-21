#pragma once

#include <stdbool.h>
#include <stddef.h>

#define TB_CLAVES_COMPARTIDAS "intensidad_zumbador,intensidad_vibrador,texto_oled"
#define TB_BYTES_TEXTO        128

typedef enum {
    TB_AVISO,
    TB_DETENER,
    TB_AJUSTES,
    TB_AJUSTES_INICIALES,
} tipo_orden_tb_t;

typedef struct {
    tipo_orden_tb_t tipo;
    bool zumbador;
    bool vibrador;
    int intensidad_zumbador; // -1 conserva el ajuste anterior.
    int intensidad_vibrador;
    bool tiene_texto;
    char texto[TB_BYTES_TEXTO + 1];
} orden_tb_t;

typedef bool (*receptor_orden_tb_t)(const orden_tb_t *orden);

bool tb_interpretar_rpc(const char *datos, size_t longitud, orden_tb_t *salida);
bool tb_interpretar_ajustes(const char *datos, size_t longitud, bool inicial, orden_tb_t *salida);
