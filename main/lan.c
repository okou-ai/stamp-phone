// SPDX-License-Identifier: GPL-3.0-or-later
// One 60-second handoff, one 30-minute browser session, all RAM only.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "lwip/sockets.h"
#include "mbedtls/constant_time.h"
#include "mbedtls/sha256.h"
#include "lan.h"

#define TOKEN_LEN 32
#define MOUSE_PORT 8081
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static struct {
    uint8_t pending[32];
    int64_t claim_by, expires;
    uint32_t client;
    char key[TOKEN_LEN+1];
} access_state;

static bool network(esp_netif_ip_info_t *ip) {
    esp_netif_t *wifi=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    return wifi && esp_netif_get_ip_info(wifi,ip)==ESP_OK && ip->ip.addr && ip->netmask.addr;
}

static uint32_t peer(int fd) {
    struct sockaddr_in addr={0};
    socklen_t len=sizeof addr;
    if(getpeername(fd,(struct sockaddr *)&addr,&len)!=0 || addr.sin_family!=AF_INET) return 0;
    return addr.sin_addr.s_addr;
}

static bool local_client(uint32_t ip) {
    esp_netif_ip_info_t info;
    return ip && ip!=htonl(INADDR_LOOPBACK) && network(&info) &&
        ((ip ^ info.ip.addr) & info.netmask.addr)==0;
}

bool from_owner(httpd_req_t *req) {
    return peer(httpd_req_to_sockfd(req))==htonl(INADDR_LOOPBACK);
}

esp_err_t lan_accept(httpd_handle_t server,int fd) {
    uint32_t ip=peer(fd);
    if(ip!=htonl(INADDR_LOOPBACK) && !local_client(ip))return ESP_FAIL;
    int one=1;
    return setsockopt(fd,IPPROTO_TCP,TCP_NODELAY,&one,sizeof one)==0?ESP_OK:ESP_FAIL;
}

static esp_err_t response(httpd_req_t *req,const char *json) {
    httpd_resp_set_type(req,"application/json");
    httpd_resp_set_hdr(req,"Cache-Control","private, no-store");
    httpd_resp_set_hdr(req,"Cross-Origin-Resource-Policy","same-origin");
    return httpd_resp_sendstr(req,json);
}

esp_err_t deny_access(httpd_req_t *req) {
    httpd_resp_set_status(req,"403 Forbidden");
    return response(req,"{\"ok\":false}");
}

static void random_token(char out[TOKEN_LEN+1]) {
    uint8_t bytes[TOKEN_LEN/2];
    esp_fill_random(bytes,sizeof bytes);
    for(int i=0;i<sizeof bytes;i++)snprintf(out+2*i,3,"%02x",bytes[i]);
}

static void issue(const uint8_t digest[32]) {
    int64_t until=esp_timer_get_time()+60000000LL;
    portENTER_CRITICAL(&lock);
    memcpy(access_state.pending,digest,32);
    access_state.claim_by=until;
    portEXIT_CRITICAL(&lock);
}

// The signed-in device owner can also issue a ticket via EspHub device messages.
// Only its SHA-256 digest goes through the message history.
bool lan_owner_grant(const char *sha256) {
    if(!sha256||strlen(sha256)!=64)return false;
    uint8_t digest[32];
    const char *hex="0123456789abcdef";
    for(int i=0;i<32;i++){
        const char *a=strchr(hex,sha256[2*i]), *b=strchr(hex,sha256[2*i+1]);
        if(!a||!b)return false;
        digest[i]=((a-hex)<<4)|(b-hex);
    }
    issue(digest);
    return true;
}

esp_err_t lan_ticket(httpd_req_t *req) {
    char flag[4],token[TOKEN_LEN+1],out[128];
    esp_netif_ip_info_t info;
    uint8_t digest[32];
    if(!from_owner(req)||httpd_req_get_hdr_value_str(req,"X-Stamp-LAN",flag,sizeof flag)!=ESP_OK||
       strcmp(flag,"1")||!network(&info))return deny_access(req);
    random_token(token);
    if(mbedtls_sha256((const unsigned char *)token,TOKEN_LEN,digest,0))return ESP_FAIL;
    issue(digest);
    snprintf(out,sizeof out,"{\"ip\":\"" IPSTR "\",\"ticket\":\"%s\"}",IP2STR(&info.ip),token);
    return response(req,out);
}

esp_err_t lan_claim(httpd_req_t *req) {
    uint32_t ip=peer(httpd_req_to_sockfd(req));
    char token[TOKEN_LEN+1],session[TOKEN_LEN+1],out[112];
    uint8_t digest[32];
    if(!local_client(ip)||httpd_req_get_hdr_value_str(req,"X-Stamp-Ticket",token,sizeof token)!=ESP_OK||
       strlen(token)!=TOKEN_LEN||mbedtls_sha256((const unsigned char *)token,TOKEN_LEN,digest,0))return deny_access(req);
    random_token(session);
    int64_t now=esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    bool valid=access_state.claim_by>now && !mbedtls_ct_memcmp(digest,access_state.pending,32);
    if(valid) {
        access_state.claim_by=0;
        access_state.client=ip;
        access_state.expires=now+1800000000LL;
        memcpy(access_state.key,session,sizeof session);
    }
    portEXIT_CRITICAL(&lock);
    if(!valid)return deny_access(req);
    snprintf(out,sizeof out,"{\"session\":\"%s\",\"seconds\":1800}",session);
    return response(req,out);
}

static bool session_ok(uint32_t ip,const char *key,bool revoke) {
    if(!ip||!key||strlen(key)!=TOKEN_LEN)return false;
    int64_t now=esp_timer_get_time();
    portENTER_CRITICAL(&lock);
    bool ok=now<access_state.expires && ip==access_state.client &&
        !mbedtls_ct_memcmp(key,access_state.key,TOKEN_LEN);
    if(ok && revoke)access_state.expires=0;
    portEXIT_CRITICAL(&lock);
    return ok;
}

static bool authorized(httpd_req_t *req,bool revoke) {
    char key[TOKEN_LEN+1];
    return httpd_req_get_hdr_value_str(req,"X-Stamp-Session",key,sizeof key)==ESP_OK &&
        session_ok(peer(httpd_req_to_sockfd(req)),key,revoke);
}

bool can_view(httpd_req_t *req) {
    return from_owner(req)||authorized(req,false);
}

esp_err_t lan_leave(httpd_req_t *req) {
    if(!authorized(req,true))return deny_access(req);
    return response(req,"{\"ok\":true}");
}

static esp_err_t preflight(httpd_req_t *req) {
    char origin[48],expected[48];
    esp_netif_ip_info_t info;
    if(!local_client(peer(httpd_req_to_sockfd(req)))||!network(&info)||
       httpd_req_get_hdr_value_str(req,"Origin",origin,sizeof origin)!=ESP_OK)return ESP_FAIL;
    snprintf(expected,sizeof expected,"http://" IPSTR,IP2STR(&info.ip));
    return strcmp(origin,expected)==0?ESP_OK:ESP_FAIL;
}

static esp_err_t reply(httpd_req_t *req,const char *text) {
    httpd_ws_frame_t frame={.type=HTTPD_WS_TYPE_TEXT,.payload=(uint8_t *)text,.len=strlen(text)};
    return httpd_ws_send_frame(req,&frame);
}

static esp_err_t input(httpd_req_t *req) {
    if(req->method==HTTP_GET)return ESP_OK;
    uint8_t data[TOKEN_LEN+1]={0};
    httpd_ws_frame_t frame={.payload=data};
    if(httpd_ws_recv_frame(req,&frame,TOKEN_LEN)!=ESP_OK||!frame.final)return ESP_FAIL;
    uint32_t ip=peer(httpd_req_to_sockfd(req));
    if(!req->sess_ctx) {
        if(frame.type!=HTTPD_WS_TYPE_TEXT||frame.len!=TOKEN_LEN||
           !session_ok(ip,(char *)data,false))return ESP_FAIL;
        req->sess_ctx=strdup((char *)data);
        if(!req->sess_ctx)return ESP_FAIL;
        return reply(req,"ready");
    }
    if(!session_ok(ip,req->sess_ctx,false))return ESP_FAIL;
    if(frame.type==HTTPD_WS_TYPE_TEXT && frame.len==4 && !memcmp(data,"ping",4))
        return reply(req,"pong");
    // dx, dy, wheel (signed), button mask and click. No input on connect.
    if(frame.type!=HTTPD_WS_TYPE_BINARY||frame.len!=5)return ESP_FAIL;
    int x=(int8_t)data[0], y=(int8_t)data[1], w=(int8_t)data[2], b=data[3], click=data[4];
    if(x< -127||y< -127||w< -127||b>7||click>2||(click&&b))return ESP_FAIL;
    return reply(req,mouse_action(x,y,w,b,click)?"ok":"failed");
}

bool lan_start(void) {
    // Keep input on its own HTTPD task so a large screenshot cannot block it.
    httpd_config_t c=HTTPD_DEFAULT_CONFIG();
    c.server_port=MOUSE_PORT;
    c.ctrl_port++;
    c.stack_size=6144;
    c.max_open_sockets=3;
    c.max_uri_handlers=1;
    c.lru_purge_enable=true;
    c.recv_wait_timeout=2;
    c.send_wait_timeout=2;
    c.open_fn=lan_accept;
    httpd_handle_t server=NULL;
    if(httpd_start(&server,&c)!=ESP_OK)return false;
    const httpd_uri_t route={.uri="/input",.method=HTTP_GET,.handler=input,
        .is_websocket=true,.ws_pre_handshake_cb=preflight};
    return httpd_register_uri_handler(server,&route)==ESP_OK;
}
