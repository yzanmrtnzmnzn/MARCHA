#include "marcha_reminders.h"
#include "sdkconfig.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "cJSON.h"
#include "config_store.h"
#include "thingsboard.h"
#include "avisos.h"

#define MAX_ALARMS 8
#define MAX_TEXT 64
#define NVS_KEY "reminders_v1"
typedef struct { char id[25],text[MAX_TEXT+1]; int minute,days,date,last,pending_day; bool enabled; } alarm_t;
typedef struct { int revision,count; alarm_t alarms[MAX_ALARMS]; } state_t;
typedef struct { char json[512],topic[80]; } request_t;
static state_t state;
static QueueHandle_t requests;
static bool publish_pending=true;
static bool was_connected;
static bool outputs_ready(void) {
#ifdef CONFIG_MARCHA_REMOTE_ALERT_OUTPUTS_READY
    return true;
#else
    return false;
#endif
}
static int64_t next_schedule_ms,next_publish_ms;

static const cJSON *item(const cJSON *obj,const char *key){return cJSON_GetObjectItemCaseSensitive(obj,key);}
static bool int_value(const cJSON *j,int min,int max,int *out){
    if(!cJSON_IsNumber(j)||j->valuedouble<(double)min||j->valuedouble>(double)max||j->valuedouble!=j->valueint)return false;
    *out=j->valueint;return true;
}
static bool valid_id(const char *s){
    if(!s||strlen(s)!=24)return false;
    for(int i=0;i<24;i++)if(!((s[i]>='a'&&s[i]<='f')||(s[i]>='0'&&s[i]<='9')))return false;
    return true;
}
static bool valid_text(const char *s){
    if(!s||!s[0]||strlen(s)>MAX_TEXT)return false;
    // Evita saltos de línea y caracteres de control que recortan la OLED.
    for(const unsigned char *p=(const unsigned char*)s;*p;p++)if(*p<32||*p==127)return false;
    return true;
}
static bool valid_date(int date){
    int y=date/10000,m=date/100%100,d=date%100;
    static const int days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    if(y<2024||y>2099||m<1||m>12||d<1)return false;
    return d<=days[m-1]+(m==2&&y%4==0);
}
static bool parse_alarm(const cJSON *j,alarm_t *a,bool internal){
    memset(a,0,sizeof(*a));
    const cJSON *id=item(j,"id"),*text=item(j,"text"),*enabled=item(j,"enabled");
    if(!cJSON_IsString(id)||!valid_id(id->valuestring)||!cJSON_IsString(text)||!valid_text(text->valuestring)||!cJSON_IsBool(enabled)||
       !int_value(item(j,"minute"),0,1439,&a->minute)||!int_value(item(j,"days"),0,127,&a->days)||
       !int_value(item(j,"date"),0,20991231,&a->date))return false;
    if(a->days==0?!valid_date(a->date):a->date!=0)return false;
    strcpy(a->id,id->valuestring);strcpy(a->text,text->valuestring);a->enabled=cJSON_IsTrue(enabled);
    if(internal&&!int_value(item(j,"last"),0,20991231,&a->last))return false;
    return true;
}
static cJSON *snapshot(const state_t *s){
    cJSON *o=cJSON_CreateObject();if(!o)return NULL;
    cJSON_AddNumberToObject(o,"revision",s->revision);
    cJSON_AddBoolToObject(o,"outputs_enabled",outputs_ready());
    cJSON *arr=cJSON_AddArrayToObject(o,"alarms");
    if(!arr){cJSON_Delete(o);return NULL;}
    for(int i=0;i<s->count;i++){
        const alarm_t *a=&s->alarms[i];cJSON *j=cJSON_CreateObject();
        if(!j){cJSON_Delete(o);return NULL;}
        cJSON_AddItemToArray(arr,j);
        cJSON_AddStringToObject(j,"id",a->id);cJSON_AddStringToObject(j,"text",a->text);
        cJSON_AddNumberToObject(j,"minute",a->minute);cJSON_AddNumberToObject(j,"days",a->days);
        cJSON_AddNumberToObject(j,"date",a->date);cJSON_AddBoolToObject(j,"enabled",a->enabled);
        cJSON_AddNumberToObject(j,"last",a->last);
    }return o;
}
static bool persist(const state_t *next){
    cJSON *o=snapshot(next);char *s=o?cJSON_PrintUnformatted(o):NULL;
    bool ok=s&&config_store_set_str(NVS_KEY,s)==ESP_OK;
    free(s);cJSON_Delete(o);return ok;
}
static void reply(const char *topic,bool ok,const char *error,bool list){
    cJSON *o=list?snapshot(&state):cJSON_CreateObject();if(!o)return;
    cJSON_AddBoolToObject(o,"ok",ok);if(error)cJSON_AddStringToObject(o,"error",error);
    char *s=cJSON_PrintUnformatted(o);if(s){thingsboard_publish_rpc_reply(topic,s);free(s);}cJSON_Delete(o);
}
static int index_of(const state_t *s,const char *id){
    for(int i=0;i<s->count;i++)if(strcmp(s->alarms[i].id,id)==0)return i;
    return -1;
}
esp_err_t marcha_reminders_init(void){
    requests=xQueueCreate(4,sizeof(request_t));if(!requests)return ESP_ERR_NO_MEM;
    char *buf=malloc(3072);if(!buf)return ESP_ERR_NO_MEM;
    esp_err_t read_err=config_store_get_str(NVS_KEY,buf,3072);
    if(read_err==ESP_OK){
        cJSON *o=cJSON_Parse(buf);const cJSON *a=item(o,"alarms");state_t loaded={0};
        bool valid=int_value(item(o,"revision"),0,2147483646,&loaded.revision)&&cJSON_IsArray(a)&&cJSON_GetArraySize(a)<=MAX_ALARMS;
        for(int i=0;valid&&i<cJSON_GetArraySize(a);i++){
            alarm_t alarm;if(!parse_alarm(cJSON_GetArrayItem(a,i),&alarm,true)||index_of(&loaded,alarm.id)>=0){valid=false;break;}
            loaded.alarms[loaded.count++]=alarm;
        }
        if(valid)state=loaded;
        cJSON_Delete(o);
    }
    free(buf);return ESP_OK;
}
bool marcha_reminders_rpc(const char *json,size_t len,const char *topic){
    // No interceptar métodos RPC originales.
    cJSON *o=cJSON_ParseWithLength(json,len);const cJSON *method=item(o,"method");
    bool remote=cJSON_IsString(method)&&(strcmp(method->valuestring,"marcha_signal")==0||strncmp(method->valuestring,"marcha_alarm_",13)==0);
    cJSON_Delete(o);if(!remote)return false;
    request_t req={0};
    if(!requests||len>=sizeof(req.json)||strlen(topic)>=sizeof(req.topic)){
        thingsboard_publish_rpc_reply(topic,"{\"ok\":false,\"error\":\"invalid_request\"}");return true;
    }
    memcpy(req.json,json,len);strcpy(req.topic,topic);
    if(xQueueSend(requests,&req,0)!=pdTRUE)thingsboard_publish_rpc_reply(topic,"{\"ok\":false,\"error\":\"busy\"}");
    return true;
}
static void process(const request_t *req,int64_t now){
    cJSON *o=cJSON_Parse(req->json);const cJSON *m=item(o,"method"),*p=item(o,"params");
    if(!cJSON_IsString(m)){reply(req->topic,false,"invalid_request",false);goto done;}
    const char *method=m->valuestring;
    if(strcmp(method,"marcha_signal")==0){
        const cJSON *t=item(p,"text");
        if(!outputs_ready())reply(req->topic,false,"hardware_not_confirmed",false);
        else if(!cJSON_IsString(t)||!valid_text(t->valuestring))reply(req->topic,false,"invalid_text",false);
        else if(iniciar_aviso_temporal(t->valuestring,false,now))reply(req->topic,true,NULL,false);
        else reply(req->topic,false,"busy_acknowledge_AUX",false);
        goto done;
    }
    if(strcmp(method,"marcha_alarm_list")==0){reply(req->topic,true,NULL,true);goto done;}
    bool up=strcmp(method,"marcha_alarm_upsert")==0,del=strcmp(method,"marcha_alarm_delete")==0;
    int rev;
    if((!up&&!del)||!int_value(item(p,"revision"),0,2147483646,&rev)){reply(req->topic,false,"invalid_request",false);goto done;}
    if(rev!=state.revision||rev==2147483646){reply(req->topic,false,"revision_conflict",true);goto done;}
    state_t next=state;
    if(up){
        alarm_t a;if(!parse_alarm(item(p,"alarm"),&a,false)){reply(req->topic,false,"invalid_alarm",false);goto done;}
        int i=index_of(&next,a.id);
        if(i<0){if(next.count==MAX_ALARMS){reply(req->topic,false,"alarm_limit",false);goto done;}i=next.count++;}
        else a.last=next.alarms[i].last;
        next.alarms[i]=a;
    }else{
        const cJSON *id=item(p,"id");int i=cJSON_IsString(id)?index_of(&next,id->valuestring):-1;
        if(i<0){reply(req->topic,false,"not_found",false);goto done;}
        for(int j=i+1;j<next.count;j++)next.alarms[j-1]=next.alarms[j];
        next.count--;
    }
    next.revision++;
    if(!persist(&next)){reply(req->topic,false,"storage_failed",false);goto done;}
    state=next;publish_pending=true;reply(req->topic,true,NULL,true);
done:cJSON_Delete(o);
}
static void schedule(int64_t now){
    if(!outputs_ready())return;
    time_t t=time(NULL);if(t<1704067200)return;
    struct tm tm;if(!localtime_r(&t,&tm))return;
    int day=(tm.tm_year+1900)*10000+(tm.tm_mon+1)*100+tm.tm_mday,minute=tm.tm_hour*60+tm.tm_min;
    int mask=1<<((tm.tm_wday+6)%7);
    for(int i=0;i<state.count;i++){
        alarm_t *a=&state.alarms[i];
        if(a->enabled&&a->last!=day&&a->minute==minute&&(a->days?(a->days&mask):a->date==day))a->pending_day=day;
        if(a->pending_day&&avisos_disponibles()){
            state_t next=state;next.alarms[i].pending_day=0;next.alarms[i].last=a->pending_day;
            if(!next.alarms[i].days){next.alarms[i].enabled=false;if(next.revision<2147483646)next.revision++;}
            if(persist(&next)&&iniciar_aviso_temporal(a->text,true,now)){state=next;publish_pending=true;}
        }
    }
}
bool marcha_reminders_busy(void){return requests&&uxQueueMessagesWaiting(requests)>0;}
int32_t marcha_reminders_next_s(void){
    if(!outputs_ready())return -1;
    time_t t=time(NULL);if(t<1704067200)return -1;
    struct tm hoy;if(!localtime_r(&t,&hoy))return -1;
    int64_t best=-1;
    for(int i=0;i<state.count;i++){
        const alarm_t *a=&state.alarms[i];
        if(a->pending_day)return 0;
        if(!a->enabled)continue;
        // Con dias de la semana basta mirar hoy y los 7 dias siguientes; sin ellos, solo su fecha.
        for(int d=0;d<(a->days?8:1);d++){
            struct tm c={0};
            if(a->days){c.tm_year=hoy.tm_year;c.tm_mon=hoy.tm_mon;c.tm_mday=hoy.tm_mday+d;}
            else{c.tm_year=a->date/10000-1900;c.tm_mon=a->date/100%100-1;c.tm_mday=a->date%100;}
            c.tm_hour=a->minute/60;c.tm_min=a->minute%60;c.tm_isdst=-1;
            time_t when=mktime(&c);if(when==(time_t)-1)continue;
            if(a->days&&!(a->days&(1<<((c.tm_wday+6)%7))))continue;
            int day=(c.tm_year+1900)*10000+(c.tm_mon+1)*100+c.tm_mday;
            if(a->last==day||(int64_t)when+59<(int64_t)t)continue;
            int64_t left=(int64_t)when-(int64_t)t;if(left<0)left=0;
            if(best<0||left<best)best=left;
            break;
        }
    }
    return best>INT32_MAX?INT32_MAX:(int32_t)best;
}
void marcha_reminders_tick(int64_t now){
    actualizar_aviso_temporal(now);
    request_t req;if(requests&&xQueueReceive(requests,&req,0)==pdTRUE)process(&req,now);
    if(now>=next_schedule_ms){next_schedule_ms=now+1000;schedule(now);}
    bool connected=thingsboard_is_connected();
    if(connected&&!was_connected)publish_pending=true;
    was_connected=connected;
    if(connected&&publish_pending&&now>=next_publish_ms){
        next_publish_ms=now+1000;
        cJSON *o=cJSON_CreateObject(),*s=snapshot(&state);
        if(o&&s){cJSON_AddItemToObject(o,"marcha_alarm_state",s);char *json=cJSON_PrintUnformatted(o);
            if(json&&thingsboard_publish_attributes(json)==ESP_OK)publish_pending=false;
            free(json);
        }else cJSON_Delete(s);
        cJSON_Delete(o);
    }
}
