#pragma once
/*
 * Calculos del FSR sin dependencias de hardware (se prueban en el PC: test/host).
 *
 * Divisor: VCC -> FSR -> nodo ADC -> R_pull -> GND
 *   V = VCC * R_pull / (R_pull + R_fsr)  =>  R_fsr = R_pull * (VCC - V) / V
 * La relacion fuerza-resistencia del FSR402 no es lineal: por eso se da una carga
 * RELATIVA (0-100 %) entre dos lecturas de calibracion del propio paciente, no newtons.
 */
#include <stdint.h>

/* Resistencia del FSR en ohmios. Devuelve -1 si V<=0 (FSR sin pulsar = circuito abierto). */
float fsr_calc_resistance_ohm(int v_mv, int vcc_mv, int r_pull_ohm);

/* Carga relativa: 0 % en zero_mv, 100 % en full_mv, recortada a [0, 100].
   Si la calibracion no es valida (full <= zero) devuelve -1. */
float fsr_calc_load_pct(int v_mv, int zero_mv, int full_mv);
