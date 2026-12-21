#include "fsr_calc.h"

float fsr_calc_resistance_ohm(int v_mv, int vcc_mv, int r_pull_ohm)
{
    if (v_mv <= 0) {
        return -1.0f;
    }
    if (v_mv >= vcc_mv) {
        return 0.0f;
    }
    return (float)r_pull_ohm * (float)(vcc_mv - v_mv) / (float)v_mv;
}

float fsr_calc_load_pct(int v_mv, int zero_mv, int full_mv)
{
    if (full_mv <= zero_mv) {
        return -1.0f;
    }
    float pct = 100.0f * (float)(v_mv - zero_mv) / (float)(full_mv - zero_mv);
    if (pct < 0.0f) {
        pct = 0.0f;
    } else if (pct > 100.0f) {
        pct = 100.0f;
    }
    return pct;
}
