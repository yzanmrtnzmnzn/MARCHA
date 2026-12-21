#include "avisos.h"
#include <stdio.h>
#include <string.h>
#include "esp_attr.h"
#include "salidas_aviso.h"

typedef struct {
    bool activo;
    uint8_t porcentaje;
} actuador_t;

static actuador_t s_zumbador = {.porcentaje = 50};
static actuador_t s_vibrador = {.porcentaje = 50};
// En memoria RTC: tras el deep sleep no se repite un texto compartido ya descartado.
static RTC_DATA_ATTR char s_texto_compartido[TB_BYTES_TEXTO + 1];
static void (*s_mostrar_texto)(const char *);

static uint32_t s_numero_aviso;
static bool s_hay_texto;

uint32_t aviso_actual(void)
{
    return (s_hay_texto || s_zumbador.activo || s_vibrador.activo) ? s_numero_aviso : 0;
}

static void nuevo_aviso(const orden_tb_t *orden)
{
    // Una pulsación iniciada en el aviso anterior no debe borrar el nuevo.
    if (++s_numero_aviso == 0) {
        s_numero_aviso = 1;
    }
    if (orden->tiene_texto) {
        s_hay_texto = orden->texto[0] != '\0';
        s_mostrar_texto(orden->texto);
    }
    if (aviso_actual()) {
        puts("AVISO activo. Mantén el botón AUX 1 segundo para detenerlo");
    }
}

static void actualizar_actuadores(void)
{
    ajustar_zumbador(s_zumbador.activo ? s_zumbador.porcentaje : 0);
    ajustar_vibrador(s_vibrador.activo ? s_vibrador.porcentaje : 0);
}

void detener_aviso(void)
{
    s_zumbador.activo = false;
    s_vibrador.activo = false;
    actualizar_actuadores();
    s_hay_texto = false;
    s_mostrar_texto("");
    puts("AVISO detenido");
}

void iniciar_avisos(void (*mostrar_texto)(const char *))
{
    s_mostrar_texto = mostrar_texto;
    actualizar_actuadores();
}

static void aplicar_ajustes(const orden_tb_t *orden)
{
    if (orden->intensidad_zumbador >= 0) {
        s_zumbador.porcentaje = orden->intensidad_zumbador;
    }
    if (orden->intensidad_vibrador >= 0) {
        s_vibrador.porcentaje = orden->intensidad_vibrador;
    }
    if (s_zumbador.activo || s_vibrador.activo) {
        actualizar_actuadores();
    }
    // Al reconectar no restaurar un texto ya descartado con AUX.
    if (orden->tiene_texto &&
        (orden->tipo == TB_AJUSTES || strcmp(s_texto_compartido, orden->texto) != 0)) {
        strcpy(s_texto_compartido, orden->texto);
        nuevo_aviso(orden);
    }
}

void aplicar_orden(const orden_tb_t *orden)
{
    switch (orden->tipo) {
    case TB_AVISO:
        s_zumbador.activo = orden->zumbador;
        s_vibrador.activo = orden->vibrador;
        actualizar_actuadores();
        nuevo_aviso(orden);
        break;
    case TB_DETENER:
        detener_aviso();
        break;
    case TB_AJUSTES:
    case TB_AJUSTES_INICIALES:
        aplicar_ajustes(orden);
        break;
    }
}

static uint32_t s_aviso_temporal;
static int64_t s_fin_temporal;

static bool s_bloqueado;

void avisos_bloquear(bool bloqueado)
{
    s_bloqueado = bloqueado;
}

bool avisos_disponibles(void)
{
    return !s_bloqueado && !aviso_actual();
}

void silenciar_aviso(void)
{
    s_zumbador.activo = false;
    s_vibrador.activo = false;
    actualizar_actuadores();
}

bool iniciar_aviso_temporal(const char *texto, bool sonido, int64_t ahora_ms)
{
    if (!avisos_disponibles() || !texto || !texto[0] || strlen(texto) > TB_BYTES_TEXTO) return false;
    orden_tb_t orden = {.tipo=TB_AVISO,.vibrador=true,.zumbador=sonido,.tiene_texto=true};
    strcpy(orden.texto,texto);
    aplicar_orden(&orden);
    s_aviso_temporal=aviso_actual();
    s_fin_temporal=ahora_ms+3000;
    return true;
}

void actualizar_aviso_temporal(int64_t ahora_ms)
{
    if (!s_aviso_temporal) return;
    if (aviso_actual()!=s_aviso_temporal) { s_aviso_temporal=0; return; }
    if (ahora_ms>=s_fin_temporal) {
        s_zumbador.activo=false;
        s_vibrador.activo=false;
        actualizar_actuadores();
        s_aviso_temporal=0;
        // El texto permanece hasta la confirmación con AUX.
    }
}
