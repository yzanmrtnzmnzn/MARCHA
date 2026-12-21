#include "marcha_test_core.h"
#include <string.h>
#include <math.h>

bool mt_active(const mt_state_t *s) { return s->phase==MT_WAITING || s->phase==MT_RUNNING; }

bool mt_start(mt_state_t *s, const char *id, mt_params_t p, int64_t now)
{
    if (!id || strlen(id)!=24 || mt_active(s)) return false;
    for (int i=0;i<24;i++) if (!((id[i]>='a'&&id[i]<='f')||(id[i]>='0'&&id[i]<='9'))) return false;
    if (p.kind==MT_FORCE) { if (p.duration_s<1 || p.duration_s>120) return false; }
    else if (p.kind==MT_SPEED || p.kind==MT_STEPS) {
        if (p.pause_ms<1000 || p.pause_ms>10000) return false;
        if (p.kind==MT_SPEED && (!isfinite(p.distance_m)||p.distance_m<0.5||p.distance_m>1000)) return false;
    } else return false;
    *s=(mt_state_t){.p=p,.phase=p.kind==MT_FORCE?MT_RUNNING:MT_WAITING,.accepted=now,.first=now,.last=now};
    memcpy(s->id,id,25);
    return true;
}
static void terminal(mt_state_t *s, mt_phase_t phase, const char *why, int64_t now)
{
    s->phase=phase; s->reason=why; s->ended=now;
}
void mt_finish(mt_state_t *s, int64_t now)
{
    if (!mt_active(s)) return;
    if (s->p.kind==MT_FORCE) {
        terminal(s,s->samples?MT_DONE:MT_ERROR,s->samples?"finished":"no_samples",now);
    } else {
        bool ok=s->count>=2 && s->last>s->first;
        terminal(s,ok?MT_DONE:MT_ERROR,ok?"finished":"not_enough_steps",now);
    }
}
void mt_cancel(mt_state_t *s,int64_t now) { if (mt_active(s)) terminal(s,MT_CANCELLED,"cancelled",now); }
void mt_sample(mt_state_t *s,int64_t now,float force,uint32_t steps)
{
    if (!mt_active(s)) return;
    if (s->p.kind==MT_FORCE) {
        if (now-s->accepted >= (int64_t)s->p.duration_s*1000) {mt_finish(s, s->accepted+(int64_t)s->p.duration_s*1000);return;}
        if (!isfinite(force)||force<0) {terminal(s,MT_ERROR,"invalid_force",now);return;}
        s->sum+=force; if (!s->samples||force>s->maximum) s->maximum=force; s->samples++; return;
    }
    if (!s->baseline) {s->baseline=true;s->previous=steps;return;}
    if (steps<s->previous) {terminal(s,MT_ERROR,"counter_reset",now);return;}
    uint32_t delta=steps-s->previous; s->previous=steps;
    if (s->phase==MT_WAITING && now-s->accepted>=30000) {terminal(s,MT_ERROR,"no_movement",now);return;}
    if (s->phase==MT_RUNNING && now-s->last>=s->p.pause_ms) {mt_finish(s,s->last);return;}
    if (s->phase==MT_RUNNING && now-s->first>=900000) {mt_finish(s,s->last);return;}
    if (delta) {
        if (s->phase==MT_WAITING) {s->phase=MT_RUNNING;s->first=now;}
        s->last=now;s->count+=delta;
    }
}
int64_t mt_elapsed(const mt_state_t *s,int64_t now)
{
    if (s->p.kind==MT_FORCE) return (mt_active(s)?now:s->ended)>s->accepted?(mt_active(s)?now:s->ended)-s->accepted:0;
    return s->count && s->last>s->first?s->last-s->first:0;
}
