#include "texto_oled.h"
#include <string.h>

static char letra_espanola(unsigned char codigo)
{
    switch (codigo) {
    case 0x81:
        return 'A';
    case 0x89:
        return 'E';
    case 0x8d:
        return 'I';
    case 0x91:
        return 'N';
    case 0x93:
        return 'O';
    case 0x9a:
    case 0x9c:
        return 'U';
    case 0xa1:
        return 'a';
    case 0xa9:
        return 'e';
    case 0xad:
        return 'i';
    case 0xb1:
        return 'n';
    case 0xb3:
        return 'o';
    case 0xba:
    case 0xbc:
        return 'u';
    default:
        return '?';
    }
}

static char siguiente_caracter(const char **texto)
{
    unsigned char primero = *(*texto)++;
    if (primero < 128) {
        return (primero >= 32 && primero <= 126) ? (char)primero : ' ';
    }
    char caracter = primero == 0xc3 ? letra_espanola(**texto) : '?';
    if (primero == 0xc2 && (unsigned char)**texto == 0xa1) {
        caracter = '!';
    }
    while ((**texto & 0xc0) == 0x80) {
        (*texto)++;
    }
    return caracter;
}

const char *preparar_fila_oled(const char *texto, char fila[COLUMNAS_OLED + 1])
{
    memset(fila, ' ', COLUMNAS_OLED);
    fila[COLUMNAS_OLED] = '\0';
    for (int i = 0; i < COLUMNAS_OLED && *texto && *texto != '\n'; i++) {
        fila[i] = siguiente_caracter(&texto);
    }
    return *texto == '\n' ? texto + 1 : texto;
}
