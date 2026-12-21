#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef enum { MT_IDLE, MT_WAITING, MT_RUNNING, MT_DONE, MT_CANCELLED, MT_ERROR } mt_phase_t;
typedef enum { MT_FORCE, MT_SPEED, MT_STEPS } mt_kind_t;
typedef struct { mt_kind_t kind; int duration_s, pause_ms; double distance_m; } mt_params_t;
typedef struct {
    mt_params_t p;
    char id[25];
    mt_phase_t phase;
    const char *reason;
    int64_t accepted, first, last, ended;
    uint32_t previous, count, samples;
    bool baseline;
    double sum, maximum;
} mt_state_t;
bool mt_start(mt_state_t *s, const char *id, mt_params_t p, int64_t now);
bool mt_active(const mt_state_t *s);
void mt_sample(mt_state_t *s, int64_t now, float force, uint32_t steps);
void mt_finish(mt_state_t *s, int64_t now);
void mt_cancel(mt_state_t *s, int64_t now);
int64_t mt_elapsed(const mt_state_t *s, int64_t now);
