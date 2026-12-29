// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include <unistd.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "lwip/sockets.h"
#include "cJSON.h"
#include "eh_agent.h"
#include "airplay.h"
#include "phone.h"
#include "lan.h"

static atomic_bool rtsp,web,running;
static bool identity(airplay_cfg *cfg) {
    if(esp_wifi_get_mac(WIFI_IF_STA,cfg->hwaddr)!=ESP_OK) return false;
    nvs_handle_t ns;
    if(nvs_open("stampCast",NVS_READWRITE,&ns)!=ESP_OK) return false;
    size_t n=sizeof cfg->ed25519_seed;
    esp_err_t e=nvs_get_blob(ns,"identity",cfg->ed25519_seed,&n);
    if(e==ESP_ERR_NVS_NOT_FOUND) {
        esp_fill_random(cfg->ed25519_seed,n);
        e=nvs_set_blob(ns,"identity",cfg->ed25519_seed,n);
        if(e==ESP_OK) e=nvs_commit(ns);
    }
    nvs_close(ns);
    return e==ESP_OK && n==sizeof cfg->ed25519_seed;
}
static void cast_log(const char *s) {
    if(strstr(s,"rtsp: cannot listen")) rtsp=false;
}
static bool probe(uint16_t port,const char *query,const char *expected) {
    int fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    if(fd<0)return false;
    struct timeval tv={.tv_sec=1};
    setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof tv);
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_port=htons(port),
                             .sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    char response[256]={0};
    bool ok=connect(fd,(struct sockaddr *)&addr,sizeof addr)==0 &&
        send(fd,query,strlen(query),0)==(int)strlen(query);
    size_t got=0;
    while(ok&&got<strlen(expected)) {
        int count=recv(fd,response+got,sizeof response-1-got,0);
        if(count<=0) {ok=false;break;}
        got+=count;
    }
    ok=ok&&!strncmp(response,expected,strlen(expected));
    close(fd);
    return ok;
}
bool receiver_ready(void) {return running&&airplay_discovery_status().advertised&&rtsp;}
int phone_status(char *buf,size_t cap) {
    airplay_discovery diag=airplay_discovery_status();
    char video[560];
    int len=video_status(video,sizeof video);
    if(len<0||len>=(int)sizeof video)return -1;
    const char *state=!running?"starting":airplay_state()==AIRPLAY_STREAMING?"streaming":
        airplay_state()==AIRPLAY_CONNECTED?"connected":receiver_ready()?"idle":"error";
    return snprintf(buf,cap,
        "{\"cast\":\"%s\",\"mdns\":%d,\"rtsp\":%d,\"web\":%d,\"connections\":%u,"
        "\"info\":%u,\"setup\":%u,\"checks\":%u,"
        "\"ble\":\"%s\",\"touch\":%u,\"tick\":%u,\"reports\":%u,\"uptime\":%u,\"internal\":%u,\"psram\":%u,%s}",
        state,(int)diag.advertised,(int)rtsp,(int)web,(unsigned)airplay_data_conns(),
        (unsigned)diag.info,(unsigned)diag.setup,(unsigned)diag.checks,
        mouse_state(),(unsigned)touch_session(),(unsigned)((esp_timer_get_time()/1000)&0x7fffffff),(unsigned)mouse_sent(),(unsigned)(esp_timer_get_time()/1000000),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_8BIT|MALLOC_CAP_INTERNAL),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),video);
}
static void publish(const char *event,const char *reply) {
    char buf[960];
    int n=phone_status(buf,sizeof buf);
    if(n>0&&n<sizeof buf) {
        ESP_LOGI("phone","%s %s",event,buf);
        eh_event(event,buf);
        if(reply) eh_message_send(buf,reply);
    }
}
static void read_command(void) {
    char *msg=eh_message_receive();
    if(!msg)return;
    cJSON *root=cJSON_Parse(msg);
    free(msg);
    cJSON *payload=cJSON_GetObjectItemCaseSensitive(root,"payload");
    char *op=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(payload,"op"));
    if(op&&!strcmp(op,"status")) publish("phone.status",cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root,"id")));
    if(op&&!strcmp(op,"lan-grant")) {
        bool ok=lan_owner_grant(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(payload,"sha256")));
        eh_event("phone.lan",ok?"{\"pending\":true}":"{\"pending\":false}");
    }
    cJSON_Delete(root);
}
static bool wifi_online(void) {
    esp_netif_t *wifi=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip;
    return wifi && esp_netif_get_ip_info(wifi,&ip)==ESP_OK && ip.ip.addr;
}
void app_main(void) {
    ESP_ERROR_CHECK(eh_agent_start());
    ESP_ERROR_CHECK(eh_manage_wifi());
    web=web_start();
    for(int i=0;!eh_connected() && (i<100||!wifi_online());i++)vTaskDelay(pdMS_TO_TICKS(100));
    eh_event("phone.start","{\"display\":\"640x420\",\"fps\":5}");
    mouse_start();
    video_start();
    for(int i=0;i<250&&!video_tested();i++)vTaskDelay(pdMS_TO_TICKS(100));
    // The board is USB powered. Avoid waiting for a modem sleep interval on
    // each interaction, subject to the C6's Wi-Fi/Bluetooth coexistence rules.
    wifi_ps_type_t ps;
    bool awake=esp_wifi_set_ps(WIFI_PS_NONE)==ESP_OK &&
        esp_wifi_get_ps(&ps)==ESP_OK && ps==WIFI_PS_NONE;
    eh_event("phone.radio",awake?"{\"ps_none\":true}":"{\"ps_none\":false}");
    airplay_cfg cfg={.name=DISPLAY_NAME,.width=DISPLAY_W,.height=DISPLAY_H,.max_fps=DISPLAY_FPS,
        .on_config=video_config,.on_au=video_frame,.on_lost=video_lost,.log=cast_log};
    running=identity(&cfg)&&airplay_start(&cfg);
    vTaskDelay(pdMS_TO_TICKS(650));
    rtsp=running&&probe(7000,"OPTIONS * RTSP/1.0\r\nCSeq: 1\r\n\r\n","RTSP/1.0 200");
    web=web&&probe(80,"GET /api/status HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n","HTTP/1.1 200");
    publish("phone.ready",NULL);
    int last=airplay_state();
    const char *ble=mouse_state();
    uint32_t touch=touch_session();
    for(;;) {
        mouse_release_due();
        int next=airplay_state();
        if(next==AIRPLAY_IDLE)video_idle();
        if(next!=last||strcmp(ble,mouse_state())||touch_session()!=touch) {
            touch=touch_session();
            last=next; ble=mouse_state(); publish("phone.change",NULL);
        }
        read_command();
        vTaskDelay(pdMS_TO_TICKS(25));
    }
}
