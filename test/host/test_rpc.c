#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "freertos/queue.h"
#include "config_store.h"
#include "thingsboard.h"
#include "marcha_reminders.h"
#include "marcha_tests.h"
#include "avisos.h"
#include "cJSON.h"

#define ID "1234567890abcdef12345678"
#define ALT "1234567890abcdef12345679"
static time_t clock_epoch=1797850800;
static char stored[3072],reply[4096],attr[4096],telemetry[4096];
static bool connected=true;
static char display[TB_BYTES_TEXTO+1];
static int motor,buzzer,plays;
struct mock_queue {size_t cap,size,count,head;unsigned char *data;};
QueueHandle_t xQueueCreate(size_t n,size_t size){
    QueueHandle_t q=calloc(1,sizeof(*q));assert(q);q->cap=n;q->size=size;q->data=calloc(n,size);assert(q->data);return q;
}
int xQueueSend(QueueHandle_t q,const void *p,TickType_t ticks){
    (void)ticks;if(q->count==q->cap)return 0;
    memcpy(q->data+((q->head+q->count)%q->cap)*q->size,p,q->size);q->count++;return 1;
}
int xQueueReceive(QueueHandle_t q,void *p,TickType_t ticks){
    (void)ticks;if(!q->count)return 0;memcpy(p,q->data+q->head*q->size,q->size);q->head=(q->head+1)%q->cap;q->count--;return 1;
}
time_t time(time_t *p){if(p)*p=clock_epoch;return clock_epoch;}
unsigned uxQueueMessagesWaiting(QueueHandle_t q){return (unsigned)q->count;}
bool thingsboard_is_connected(void){return connected;}
void ajustar_vibrador(uint8_t v){if(v&&!motor)plays++;motor=v;}
void ajustar_zumbador(uint8_t v){buzzer=v;}
static void show(const char *s){assert(strlen(s)<sizeof(display));strcpy(display,s);}
esp_err_t config_store_get_str(const char *key,char *out,size_t cap){
    assert(!strcmp(key,"reminders_v1"));if(!stored[0])return ESP_ERR_NVS_NOT_FOUND;assert(strlen(stored)<cap);strcpy(out,stored);return ESP_OK;
}
esp_err_t config_store_set_str(const char *key,const char *v){
    assert(!strcmp(key,"reminders_v1"));assert(strlen(v)<sizeof(stored));strcpy(stored,v);return ESP_OK;
}
esp_err_t thingsboard_publish_rpc_reply(const char *topic,const char *json){
    assert(!strcmp(topic,"v1/devices/me/rpc/response/42"));assert(strlen(json)<sizeof(reply));strcpy(reply,json);return ESP_OK;
}
esp_err_t thingsboard_publish_attributes(const char *json){assert(strlen(json)<sizeof(attr));strcpy(attr,json);return ESP_OK;}
esp_err_t thingsboard_publish_telemetry(const char *json){assert(strlen(json)<sizeof(telemetry));strcpy(telemetry,json);return ESP_OK;}
static void tick(int64_t at,float force,uint32_t supports){
    marcha_tests_sample(at,force,supports);marcha_reminders_tick(at);marcha_tests_tick(at);
}
static cJSON *rpc(const char *json,int64_t at){
    reply[0]=0;
    const char *topic="v1/devices/me/rpc/response/42";
    assert(marcha_tests_rpc(json,strlen(json),topic)||marcha_reminders_rpc(json,strlen(json),topic));
    tick(at,10,0);assert(reply[0]);cJSON *o=cJSON_Parse(reply);assert(o);return o;
}
static const cJSON *get(const cJSON *o,const char *key){return cJSON_GetObjectItemCaseSensitive(o,key);}
static void ok(cJSON *o){assert(cJSON_IsTrue(get(o,"ok")));cJSON_Delete(o);}
static void error(cJSON *o,const char *msg){
    assert(!cJSON_IsTrue(get(o,"ok")));assert(!strcmp(get(o,"error")->valuestring,msg));cJSON_Delete(o);
}
int main(void){
    setenv("TZ","UTC",1);tzset();iniciar_avisos(show);
    assert(marcha_reminders_init()==ESP_OK&&marcha_tests_init()==ESP_OK);
    const char *legacy="{\"method\":\"aviso\",\"params\":{\"texto\":\"legacy\"}}";
    assert(!marcha_tests_rpc(legacy,strlen(legacy),"legacy")&&!marcha_reminders_rpc(legacy,strlen(legacy),"legacy"));
    cJSON *o=rpc("{\"method\":\"marcha_test_status\",\"params\":{}}",100);
    assert(!strcmp(get(get(o,"test"),"state")->valuestring,"idle"));
#ifdef HOST_SIMULATED_HARDWARE
    assert(cJSON_IsTrue(get(get(o,"test"),"force_ready"))&&cJSON_IsTrue(get(get(o,"test"),"motion_ready")));
#else
    assert(!cJSON_IsTrue(get(get(o,"test"),"force_ready"))&&!cJSON_IsTrue(get(get(o,"test"),"motion_ready")));
#endif
    ok(o);
    const char *signal="{\"method\":\"marcha_signal\",\"params\":{\"text\":\"Hola mundo\"}}";
    const char *force="{\"method\":\"marcha_test_start\",\"params\":{\"test_id\":\"" ALT "\",\"kind\":\"force\",\"duration_s\":1}}";
#ifdef HOST_SIMULATED_HARDWARE
    ok(rpc(signal,200));assert(motor&&!buzzer&&!strcmp(display,"Hola mundo"));
    tick(3199,10,0);assert(motor);
    tick(3200,10,0);assert(!motor&&!buzzer&&!strcmp(display,"Hola mundo")&&aviso_actual());
    detener_aviso();assert(!display[0]);
    ok(rpc(force,3300));for(int i=1;i<=11;i++)tick(3300+i*100,10,0);
    o=rpc("{\"method\":\"marcha_test_result\",\"params\":{\"test_id\":\"" ALT "\"}}",4500);
    assert(!strcmp(get(get(o,"test"),"state")->valuestring,"completed"));
    assert(get(get(o,"test"),"mean_n")->valuedouble==10);ok(o);assert(strstr(telemetry,"marcha_test_result"));
#else
    error(rpc(signal,200),"hardware_not_confirmed");
    error(rpc(force,3300),"sensor_not_ready");
    assert(!plays);
#endif
    time_t due=clock_epoch+60;struct tm dt;localtime_r(&due,&dt);
    int date=(dt.tm_year+1900)*10000+(dt.tm_mon+1)*100+dt.tm_mday,minute=dt.tm_hour*60+dt.tm_min;
    char request[512];
    snprintf(request,sizeof(request),"{\"method\":\"marcha_alarm_upsert\",\"params\":{\"revision\":0,\"alarm\":{\"id\":\"" ID "\",\"text\":\"Alarma\",\"minute\":%d,\"days\":0,\"date\":%d,\"enabled\":true}}}",minute,date);
    o=rpc(request,5000);assert(get(o,"revision")->valueint==1);ok(o);
    assert(strstr(stored,"Alarma"));error(rpc(request,5100),"revision_conflict");
    const char *list="{\"method\":\"marcha_alarm_list\",\"params\":{}}";
    assert(marcha_reminders_init()==ESP_OK);
    o=rpc(list,5200);assert(get(o,"revision")->valueint==1&&cJSON_GetArraySize(get(o,"alarms"))==1);ok(o);
    clock_epoch=due;tick(6200,10,0);
#ifdef HOST_SIMULATED_HARDWARE
    assert(motor&&buzzer&&!strcmp(display,"Alarma"));
    tick(9200,10,0);assert(!motor&&!buzzer&&!strcmp(display,"Alarma"));detener_aviso();
    assert(strstr(stored,"\"enabled\":false"));
    int revision=2;
#else
    assert(!motor&&!buzzer&&strstr(stored,"\"enabled\":true"));
    int revision=1;
#endif
    snprintf(request,sizeof(request),"{\"method\":\"marcha_alarm_delete\",\"params\":{\"revision\":%d,\"id\":\"" ID "\"}}",revision);
    o=rpc(request,9300);assert(cJSON_GetArraySize(get(o,"alarms"))==0);ok(o);
#ifdef HOST_SIMULATED_HARDWARE
    /* Repeticion en dias seleccionados, sin duplicados, y edicion a diaria. */
    due=clock_epoch+60;localtime_r(&due,&dt);minute=dt.tm_hour*60+dt.tm_min;
    int mask=1<<((dt.tm_wday+6)%7);
    snprintf(request,sizeof(request),"{\"method\":\"marcha_alarm_upsert\",\"params\":{\"revision\":3,\"alarm\":{\"id\":\"" ID "\",\"text\":\"Semanal\",\"minute\":%d,\"days\":%d,\"date\":0,\"enabled\":true}}}",minute,mask);
    ok(rpc(request,9400));int prior=plays;
    clock_epoch=due;tick(10500,10,0);assert(plays==prior+1);
    tick(13500,10,0);detener_aviso();tick(14500,10,0);assert(plays==prior+1);
    clock_epoch=due+86400;tick(15500,10,0);assert(plays==prior+1);
    clock_epoch=due+7*86400;tick(16500,10,0);assert(plays==prior+2);
    tick(19500,10,0);detener_aviso();
    snprintf(request,sizeof(request),"{\"method\":\"marcha_alarm_upsert\",\"params\":{\"revision\":4,\"alarm\":{\"id\":\"" ID "\",\"text\":\"Diaria\",\"minute\":%d,\"days\":127,\"date\":0,\"enabled\":true}}}",minute);
    clock_epoch=due+7*86400+60;ok(rpc(request,20000));
    clock_epoch=due+8*86400;tick(21000,10,0);assert(plays==prior+3);
    tick(24000,10,0);detener_aviso();
    /* Velocidad usando contador de apoyos del muestreo simulado. */
    ok(rpc("{\"method\":\"marcha_test_start\",\"params\":{\"test_id\":\"" ID "\",\"kind\":\"speed\",\"pause_ms\":1000,\"distance_m\":5}}",25000));
    for(int i=1;i<=21;i++)tick(25000+i*100,10,i>=10?2:i>=5?1:0);
    /* Consulta antes de tomar otra muestra con un contador ficticio. */
    o=rpc("{\"method\":\"marcha_test_result\",\"params\":{\"test_id\":\"" ID "\"}}",27200);
    assert(!strcmp(get(get(o,"test"),"state")->valuestring,"completed"));
    assert(get(get(o,"test"),"supports")->valueint==2);assert(get(get(o,"test"),"speed_m_s")->valuedouble==10);ok(o);
#endif
#ifdef HOST_SIMULATED_HARDWARE
    /* Proxima alarma: la diaria de las 'minute' ya ha sonado hoy, toca manana a la misma hora. */
    clock_epoch=due+8*86400+600;assert(marcha_reminders_next_s()==86400-600);
    clock_epoch=due+9*86400-1;assert(marcha_reminders_next_s()==1);
    /* Durante un SOS (bloqueado) no suena ni se da por hecha; suena al terminar. */
    clock_epoch=due+9*86400;avisos_bloquear(true);prior=plays;char before[3072];strcpy(before,stored);
    tick(30000,10,0);tick(31100,10,0);
    assert(plays==prior&&!strcmp(before,stored)&&marcha_reminders_next_s()==0);
    error(rpc(signal,31200),"busy_acknowledge_AUX");
    avisos_bloquear(false);tick(32300,10,0);assert(plays==prior+1&&!strcmp(display,"Diaria"));
    tick(35400,10,0);assert(!motor&&!buzzer);detener_aviso();assert(marcha_reminders_next_s()==86400);
    /* Alarma de una sola fecha, dentro de 3 dias, en otra zona horaria. */
    setenv("TZ","CET-1CEST,M3.5.0,M10.5.0/3",1);tzset();
    due=clock_epoch-clock_epoch%60+3*86400;localtime_r(&due,&dt);
    ok(rpc("{\"method\":\"marcha_alarm_delete\",\"params\":{\"revision\":5,\"id\":\"" ID "\"}}",36000));
    assert(marcha_reminders_next_s()==-1);
    snprintf(request,sizeof(request),"{\"method\":\"marcha_alarm_upsert\",\"params\":{\"revision\":6,\"alarm\":{\"id\":\"" ID "\",\"text\":\"Cita\",\"minute\":%d,\"days\":0,\"date\":%d,\"enabled\":true}}}",
        dt.tm_hour*60+dt.tm_min,(dt.tm_year+1900)*10000+(dt.tm_mon+1)*100+dt.tm_mday);
    ok(rpc(request,37000));assert(marcha_reminders_next_s()==(int)(due-clock_epoch));
    /* Un sensor que no responde manda sobre menuconfig. */
    marcha_tests_set_sensors(false,true);
    error(rpc("{\"method\":\"marcha_test_start\",\"params\":{\"test_id\":\"3234567890abcdef12345678\",\"kind\":\"force\",\"duration_s\":1}}",38000),"sensor_not_ready");
#endif
    puts("OK: RPC, restricciones de hardware, alarmas persistentes, revision, senal/alarma de 3 s y AUX.");
}
