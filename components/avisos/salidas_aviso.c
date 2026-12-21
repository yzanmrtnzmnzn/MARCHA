#include "salidas_aviso.h"

static volatile bool s_zumbador = false;
static volatile bool s_vibrador = false;

void ajustar_zumbador(uint8_t porcentaje)
{
    s_zumbador = porcentaje > 0;
}

void ajustar_vibrador(uint8_t porcentaje)
{
    s_vibrador = porcentaje > 0;
}

bool aviso_pide_zumbador(void)
{
    return s_zumbador;
}

bool aviso_pide_vibrador(void)
{
    return s_vibrador;
}
