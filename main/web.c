// SPDX-License-Identifier: GPL-3.0-or-later
#include <string.h>
#include <stdio.h>
#include <limits.h>
#include "phone.h"
#include "touch.h"
#include "esp_timer.h"
#include "lan.h"
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "lwip/sockets.h"
#include "eh_agent.h"

extern const char index_html[] asm("_binary_index_html_start");
static esp_err_t send_data(httpd_req_t *req,const char *type,const char *buf,size_t n) {
    httpd_resp_set_type(req,type);
    httpd_resp_set_hdr(req,"Cache-Control","private, no-store");
    httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");
    httpd_resp_set_hdr(req,"Cross-Origin-Resource-Policy","same-origin");
    return httpd_resp_send(req,buf,n);
}
extern const char probe_html[] asm("_binary_probe_html_start");
static esp_err_t probe_page(httpd_req_t *req) {
    httpd_resp_set_hdr(req,"Content-Security-Policy","default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; frame-ancestors 'none'; base-uri 'none'");
    httpd_resp_set_hdr(req,"Referrer-Policy","no-referrer");
    return send_data(req,"text/html; charset=utf-8",probe_html,strlen(probe_html));
}
static esp_err_t home(httpd_req_t *req) {
    httpd_resp_set_hdr(req,"Referrer-Policy","no-referrer");
    httpd_resp_set_hdr(req,"Content-Security-Policy","connect-src 'self' ws:; default-src 'self'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src 'self' blob:; frame-ancestors 'none'; base-uri 'none'");
    return send_data(req,"text/html; charset=utf-8",index_html,strlen(index_html));
}
static esp_err_t status(httpd_req_t *req) {
    if(!can_view(req))return deny_access(req);
    char buf[960];
    int n=phone_status(buf,sizeof buf);
    return n>0&&n<sizeof buf?send_data(req,"application/json",buf,n):ESP_FAIL;
}
static esp_err_t unavailable(httpd_req_t *req,const char *msg) {
    httpd_resp_set_status(req,"503 Service Unavailable");
    return send_data(req,"text/plain",msg,strlen(msg));
}
static esp_err_t snapshot(httpd_req_t *req) {
    if(!can_view(req))return deny_access(req);
    uint8_t *buf=heap_caps_malloc(SNAP_MAX,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!buf)return unavailable(req,"Busy");
    uint32_t stream=0,seq=0;
    size_t n=video_snapshot(buf,SNAP_MAX,&stream,&seq);
    char frame[40];
    snprintf(frame,sizeof frame,"%u-%u",(unsigned)stream,(unsigned)seq);
    httpd_resp_set_hdr(req,"X-Stamp-Frame",frame);
    if(!n)httpd_resp_set_status(req,"204 No Content");
    esp_err_t e=send_data(req,"image/jpeg",(char*)buf,n);
    free(buf);
    return e;
}
static bool get_val(cJSON *o,const char *key,int min,int max,int *v) {
    cJSON *item=cJSON_GetObjectItemCaseSensitive(o,key);
    if(!item){*v=0;return true;}
    if(!cJSON_IsNumber(item)||item->valuedouble!=item->valueint||
        item->valueint<min||item->valueint>max)return false;
    *v=item->valueint;return true;
}
bool mouse_action(int x,int y,int w,int b,int click) {
    bool ok=mouse_move(x,y,w,click?click:b);
    if(ok&&click) {
        vTaskDelay(pdMS_TO_TICKS(40));
        ok=mouse_move(0,0,0,0);
    }
    return ok;
}
static esp_err_t re_pair(httpd_req_t *req) {
    char intent[32];
    if(!can_view(req)||httpd_req_get_hdr_value_str(req,"X-Stamp-Pair",intent,sizeof intent)!=ESP_OK||
       strcmp(intent,"replace-once"))return deny_access(req);
    allow_repair();
    return send_data(req,"application/json","{\"ok\":true}",11);
}
static esp_err_t tap(httpd_req_t *req,cJSON *o) {
    int x,y,w,h,rotation,stream,seq,reports,session,ts;
    // Exactly ten integer fields, no extra fields or duplicate keys.
    bool valid=cJSON_IsObject(o) && cJSON_GetArraySize(o)==10 &&
        cJSON_GetObjectItemCaseSensitive(o,"x")&&get_val(o,"x",0,AXIS_MAX,&x)&&
        cJSON_GetObjectItemCaseSensitive(o,"y")&&get_val(o,"y",0,AXIS_MAX,&y)&&
        cJSON_GetObjectItemCaseSensitive(o,"rotation")&&get_val(o,"rotation",0,270,&rotation)&&
        cJSON_GetObjectItemCaseSensitive(o,"reports")&&get_val(o,"reports",0,INT_MAX,&reports)&&
        get_val(o,"width",1,2048,&w)&&w &&get_val(o,"height",1,2048,&h)&&h &&
        get_val(o,"stream",1,INT_MAX,&stream)&&stream &&
        get_val(o,"seq",1,INT_MAX,&seq)&&seq &&
        get_val(o,"touch",1,INT_MAX,&session)&&session &&
        cJSON_GetObjectItemCaseSensitive(o,"tick")&&get_val(o,"tick",0,INT_MAX,&ts)&&
        touch_map(w,h,rotation,&x,&y);
    cJSON_Delete(o);
    if(!valid)return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid touch command");
    const char *reason=NULL;
    if(touch_session()!=session)reason="link";
    else if(mouse_sent()!=reports)reason="reports";
    else if((((uint32_t)(esp_timer_get_time()/1000)-(uint32_t)ts)&0x7fffffffU)>2400)reason="tick";
    else reason=video_tap_block(w,h,stream,seq);
    if(reason){
        // This is the only response that certifies no press was submitted.
        // Never return it following a BLE call, including for a failed lift.
        char json[96];
        int n=snprintf(json,sizeof json,
            "{\"ok\":false,\"sent\":false,\"reason\":\"%s\",\"seq\":%u}",reason,(unsigned)seq);
        eh_event("phone.tap_block",json);
        httpd_resp_set_status(req,"409 Conflict");
        return send_data(req,"application/json",json,n);
    }
    if(!touch_tap(x,y,session,reports))return unavailable(req,"Touch not confirmed");
    char out[96];
    int n=snprintf(out,sizeof out,"{\"ok\":true,\"reports\":%u,\"x\":%d,\"y\":%d}",(unsigned)mouse_sent(),x,y);
    return send_data(req,"application/json",out,n);
}
static esp_err_t movement(httpd_req_t *req) {
    bool point=req->user_ctx!=NULL;
    if(!(point?can_view(req):from_owner(req)))return deny_access(req);
    char buf[240],header[8];
    if(!req->content_len||req->content_len>=sizeof buf||
        httpd_req_get_hdr_value_str(req,point?"X-Stamp-Touch":"X-Stamp-Mouse",header,sizeof header)!=ESP_OK||
        strcmp(header,"1"))return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Missing input command");
    size_t n=0;
    while(n<req->content_len) {
        int got=httpd_req_recv(req,buf+n,req->content_len-n);
        if(got<=0)return ESP_FAIL;
        n+=got;
    }
    buf[n]=0;
    int x,y,w,b,click,limit=127;
    cJSON *o=cJSON_ParseWithOpts(buf,NULL,true);
    if(point)return tap(req,o);
    bool valid=cJSON_IsObject(o)&&get_val(o,"dx",-limit,limit,&x)&&get_val(o,"dy",-limit,limit,&y)&&
        get_val(o,"wheel",-127,127,&w)&&get_val(o,"buttons",0,7,&b)&&get_val(o,"click",0,2,&click)&&
        !(b&&click);
    cJSON_Delete(o);
    if(!valid)return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid mouse command");
    bool ok=mouse_action(x,y,w,b,click);
    if(!ok)return unavailable(req,"HID unavailable");
    return send_data(req,"application/json","{\"ok\":true}",11);
}
bool web_start(void) {
    httpd_config_t c=HTTPD_DEFAULT_CONFIG();
    c.open_fn=lan_accept;
    c.stack_size=10240;
    c.max_uri_handlers=12;
    c.lru_purge_enable=true;
    c.recv_wait_timeout=3;
    c.send_wait_timeout=4;
    httpd_handle_t http=NULL;
    if(httpd_start(&http,&c)!=ESP_OK)return false;
    const httpd_uri_t routes[]={
        {.uri="/",.method=HTTP_GET,.handler=home},
        {.uri="/api/status",.method=HTTP_GET,.handler=status},
        {.uri="/snapshot.jpg",.method=HTTP_GET,.handler=snapshot},
        {.uri="/api/mouse",.method=HTTP_POST,.handler=movement},
        {.uri="/api/tap",.method=HTTP_POST,.handler=movement,.user_ctx=(void *)"tap"},
        {.uri="/api/pair",.method=HTTP_POST,.handler=re_pair},
        {.uri="/probe",.method=HTTP_GET,.handler=probe_page},
        {.uri="/api/lan",.method=HTTP_POST,.handler=lan_ticket},
        {.uri="/api/claim",.method=HTTP_POST,.handler=lan_claim},
        {.uri="/api/leave",.method=HTTP_POST,.handler=lan_leave}
    };
    for(int i=0;i<sizeof routes/sizeof routes[0];i++)
        if(httpd_register_uri_handler(http,&routes[i])!=ESP_OK)return false;
    eh_tunnel_config_t tunnel=EH_TUNNEL_CONFIG_DEFAULT();
    tunnel.local_port=c.server_port;
    return eh_tunnel_enable(&tunnel)==ESP_OK && lan_start();
}
