#include "marcha_tests.h"
#include "marcha_test_core.h"
#include "sdkconfig.h"
#include "thingsboard.h"
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include <stdlib.h>
#include <string.h>

typedef struct {char json[512],topic[80];} request_t;
static QueueHandle_t requests;
static mt_state_t state;
static bool pending;
static int64_t next_publish;
static const char *phase_name[]={"idle","waiting","running","completed","cancelled","error"};
static const char *kind_name[]={"force","speed","steps"};
static bool force_hw=true,motion_hw=true;
void marcha_tests_set_sensors(bool force,bool motion){force_hw=force;motion_hw=motion;}
static bool force_ready(void) {
#ifdef CONFIG_MARCHA_TEST_FORCE_READY
    return force_hw;
#else
    return false;
#endif
}
static bool motion_ready(void) {
#ifdef CONFIG_MARCHA_TEST_MOTION_READY
    return motion_hw;
#else
    return false;
#endif
}
static const cJSON *item(const cJSON *o,const char *k){return cJSON_GetObjectItemCaseSensitive(o,k);}
static bool is_id(const cJSON *j){
    if(!cJSON_IsString(j)||strlen(j->valuestring)!=24)return false;
    for(int i=0;i<24;i++){char c=j->valuestring[i];if(!((c>='0'&&c<='9')||(c>='a'&&c<='f')))return false;}return true;
}
static bool integer(const cJSON *j,int min,int max,int *out){
    if(!cJSON_IsNumber(j)||j->valuedouble<min||j->valuedouble>max||j->valuedouble!=j->valueint)return false;
    *out=j->valueint;return true;
}
static cJSON *result(int64_t now){
    cJSON *r=cJSON_CreateObject();if(!r)return NULL;
    cJSON_AddStringToObject(r,"state",phase_name[state.phase]);
    cJSON_AddBoolToObject(r,"force_ready",force_ready());cJSON_AddBoolToObject(r,"motion_ready",motion_ready());
    if(state.phase==MT_IDLE)return r;
    cJSON_AddStringToObject(r,"test_id",state.id);cJSON_AddStringToObject(r,"kind",kind_name[state.p.kind]);
    cJSON_AddNumberToObject(r,"elapsed_ms",(double)mt_elapsed(&state,now));
    if(state.reason)cJSON_AddStringToObject(r,"reason",state.reason);
    if(state.p.kind==MT_FORCE){
        cJSON_AddNumberToObject(r,"samples",state.samples);
        if(state.samples){cJSON_AddNumberToObject(r,"mean_n",state.sum/state.samples);cJSON_AddNumberToObject(r,"max_n",state.maximum);}
    }else{
        double ms=(double)mt_elapsed(&state,now);
        cJSON_AddNumberToObject(r,"supports",state.count);
        if(state.count>=2&&ms>0)cJSON_AddNumberToObject(r,"cadence_apm",60000.0*(state.count-1)/ms);
        if(state.p.kind==MT_SPEED){
            cJSON_AddNumberToObject(r,"distance_m",state.p.distance_m);
            if(state.phase==MT_DONE&&ms>0)cJSON_AddNumberToObject(r,"speed_m_s",state.p.distance_m*1000/ms);
        }
    }
    return r;
}
static void reply(const char *topic,bool ok,const char *error,int64_t now){
    cJSON *o=cJSON_CreateObject();if(!o)return;
    cJSON_AddBoolToObject(o,"ok",ok);if(error)cJSON_AddStringToObject(o,"error",error);
    cJSON *r=result(now);if(r)cJSON_AddItemToObject(o,"test",r);
    char *s=cJSON_PrintUnformatted(o);if(s){thingsboard_publish_rpc_reply(topic,s);free(s);}cJSON_Delete(o);
}
esp_err_t marcha_tests_init(void){requests=xQueueCreate(4,sizeof(request_t));return requests?ESP_OK:ESP_ERR_NO_MEM;}
bool marcha_tests_rpc(const char *json,size_t len,const char *topic){
    cJSON *o=cJSON_ParseWithLength(json,len);const cJSON *m=item(o,"method");
    bool remote=cJSON_IsString(m)&&strncmp(m->valuestring,"marcha_test_",12)==0;
    cJSON_Delete(o);if(!remote)return false;
    request_t req={0};
    if(!requests||len>=sizeof(req.json)||strlen(topic)>=sizeof(req.topic)){
        thingsboard_publish_rpc_reply(topic,"{\"ok\":false,\"error\":\"invalid_request\"}");return true;
    }
    memcpy(req.json,json,len);strcpy(req.topic,topic);
    if(xQueueSend(requests,&req,0)!=pdTRUE)thingsboard_publish_rpc_reply(topic,"{\"ok\":false,\"error\":\"busy\"}");
    return true;
}
static bool parse_start(const cJSON *p,mt_params_t *out){
    const cJSON *k=item(p,"kind");if(!cJSON_IsString(k))return false;
    if(!strcmp(k->valuestring,"force")){out->kind=MT_FORCE;return integer(item(p,"duration_s"),1,120,&out->duration_s);}
    if(!strcmp(k->valuestring,"speed")){out->kind=MT_SPEED;const cJSON *d=item(p,"distance_m");
        if(!cJSON_IsNumber(d)||!(d->valuedouble>=0.5&&d->valuedouble<=1000))return false;
        out->distance_m=d->valuedouble;
    }else if(!strcmp(k->valuestring,"steps"))out->kind=MT_STEPS;else return false;
    return integer(item(p,"pause_ms"),1000,10000,&out->pause_ms);
}
static void process(const request_t *req,int64_t now){
    cJSON *o=cJSON_Parse(req->json);const cJSON *m=item(o,"method"),*p=item(o,"params");
    bool ok=false;const char *err="invalid_request";
    if(!cJSON_IsString(m)||!cJSON_IsObject(p))goto done;
    const char *method=m->valuestring;
    if(!strcmp(method,"marcha_test_status")){ok=true;goto done;}
    const cJSON *id=item(p,"test_id");if(!is_id(id))goto done;
    if(!strcmp(method,"marcha_test_start")){
        mt_params_t conf={0};if(!parse_start(p,&conf))goto done;
        if(!strcmp(id->valuestring,state.id)){ok=true;goto done;}
        if(mt_active(&state)){err="busy";goto done;}
        if(pending){err="pending_publish";goto done;}
        if((conf.kind==MT_FORCE&&!force_ready())||(conf.kind!=MT_FORCE&&!motion_ready())){err="sensor_not_ready";goto done;}
        ok=mt_start(&state,id->valuestring,conf,now);if(ok)pending=false;goto done;
    }
    if(strcmp(id->valuestring,state.id)){err="test_not_found";goto done;}
    if(!strcmp(method,"marcha_test_result")){ok=true;goto done;}
    bool was_active=mt_active(&state);
    if(!strcmp(method,"marcha_test_finish")){mt_finish(&state,now);ok=true;}
    else if(!strcmp(method,"marcha_test_cancel")){mt_cancel(&state,now);ok=true;}
    if(was_active&&!mt_active(&state))pending=true;
done:reply(req->topic,ok,ok?NULL:err,now);cJSON_Delete(o);
}
bool marcha_tests_active(void){return mt_active(&state);}
bool marcha_tests_busy(void){
    return mt_active(&state)||(pending&&thingsboard_is_connected())||(requests&&uxQueueMessagesWaiting(requests)>0);
}
void marcha_tests_sample(int64_t now,float force,uint32_t steps){
    bool active=mt_active(&state);mt_sample(&state,now,force,steps);
    if(active&&!mt_active(&state))pending=true;
}
void marcha_tests_tick(int64_t now){
    request_t req;if(requests&&xQueueReceive(requests,&req,0)==pdTRUE)process(&req,now);
    if(!pending||now<next_publish||!thingsboard_is_connected())return;
    next_publish=now+1000;cJSON *o=cJSON_CreateObject();if(!o)return;cJSON *r=result(now);
    if(r){cJSON_AddItemToObject(o,"marcha_test_result",r);char *s=cJSON_PrintUnformatted(o);
        if(s&&thingsboard_publish_telemetry(s)==ESP_OK)pending=false;
        free(s);}
    cJSON_Delete(o);
}
