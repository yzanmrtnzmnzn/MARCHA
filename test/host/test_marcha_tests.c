#include "marcha_test_core.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define ID "1234567890abcdef12345678"
#define ALT "2234567890abcdef12345678"
static void force_test(void){
 mt_state_t s={0}; mt_params_t p={.kind=MT_FORCE,.duration_s=1};
 assert(mt_start(&s,ID,p,100));
 assert(!mt_start(&s,ALT,p,120));
 mt_sample(&s,100,10,0);mt_sample(&s,120,20,0);mt_sample(&s,1099,30,0);
 mt_sample(&s,1100,99,0);
 assert(s.phase==MT_DONE&&s.samples==3&&s.sum/3==20&&s.maximum==30&&mt_elapsed(&s,1100)==1000);
 assert(mt_start(&s,ALT,p,2000));mt_sample(&s,2000,NAN,0);assert(s.phase==MT_ERROR);
}
static void movement_test(void){
 mt_state_t s={0}; mt_params_t p={.kind=MT_SPEED,.pause_ms=3000,.distance_m=5};
 assert(mt_start(&s,ID,p,0));mt_sample(&s,20,0,50);
 assert(s.phase==MT_WAITING);mt_sample(&s,500,0,51);mt_sample(&s,1000,0,52);mt_sample(&s,1500,0,53);
 assert(s.phase==MT_RUNNING&&s.count==3&&mt_elapsed(&s,2000)==1000);
 mt_sample(&s,4500,0,53);assert(s.phase==MT_DONE&&s.count==3&&mt_elapsed(&s,4500)==1000);
 p.kind=MT_STEPS;assert(mt_start(&s,ALT,p,5000));mt_sample(&s,5020,0,53);mt_sample(&s,5500,0,54);
 mt_cancel(&s,6000);assert(s.phase==MT_CANCELLED);
 assert(mt_start(&s,ID,p,7000));mt_sample(&s,7020,0,100);mt_sample(&s,7500,0,99);assert(s.phase==MT_ERROR);
 assert(mt_start(&s,ID,p,8000));mt_sample(&s,8020,0,10);mt_sample(&s,38000,0,10);assert(s.phase==MT_ERROR);
 p.pause_ms=500;assert(!mt_start(&s,ID,p,39000));
}
int main(void){force_test();movement_test();puts("OK: motor de test, duracion, pausa, cancelacion, contador, limites y exclusividad.");}
