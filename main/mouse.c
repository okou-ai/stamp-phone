// BLE HID over GATT. No report is generated at boot or on pairing.
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "phone.h"
#include "touch.h"
#include "esp_random.h"
#include "host/ble_store.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_hosted.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "services/bas/ble_svc_bas.h"
#include "eh_agent.h"

void ble_store_config_init(void);
static const char *TAG="mouse";
static const uint8_t report_map[]={
    0x05,1, 0x09,2, 0xa1,1, 0x85,1, 0x09,1, 0xa1,0,  // mouse, report 1, pointer
    0x05,9, 0x19,1, 0x29,3, 0x15,0, 0x25,1, 0x95,3, 0x75,1, 0x81,2,
    0x95,1, 0x75,5, 0x81,3,                              // buttons + pad
    0x05,1, 0x09,0x30, 0x09,0x31, 0x09,0x38,              // X, Y, vertical wheel
    0x15,0x81, 0x25,0x7f, 0x75,8, 0x95,3, 0x81,6, 0xc0,0xc0,
    TOUCH_MAP
};
static uint16_t input_handle,boot_handle,touch_handle;
static atomic_bool touch_sub;
static atomic_uint connection_id, replace_until, announce_at;
static uint32_t now_ms(void){return (uint32_t)(esp_timer_get_time()/1000);}
static const uint8_t empty_touch[TOUCH_BYTES]={0};
static atomic_uint link = BLE_HS_CONN_HANDLE_NONE, sent;
static atomic_bool encrypted,subscribed,boot_sub,advertising,failed;
static atomic_uchar protocol=1, held;
static SemaphoreHandle_t tx_lock;
static int64_t release_at;
static uint8_t addr_type;

static int data(struct ble_gatt_access_ctxt *c,const void *p,uint16_t n) {
    return os_mbuf_append(c->om,p,n)==0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}
static int attr(uint16_t conn,uint16_t id,struct ble_gatt_access_ctxt *c,void *arg) {
    if (c->op==BLE_GATT_ACCESS_OP_READ_DSC) return data(c,(uint8_t[]){arg?2:1,1},2);
    if(arg)return data(c,empty_touch,sizeof empty_touch);
    uint16_t u=ble_uuid_u16(c->chr->uuid);
    if(c->op==BLE_GATT_ACCESS_OP_WRITE_CHR) {
        uint8_t val;
        if(OS_MBUF_PKTLEN(c->om)!=1 || os_mbuf_copydata(c->om,0,1,&val) || val>1)
            return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
        if(u==0x2a4e) protocol=val;
        return 0;
    }
    switch(u) {
        case 0x2a4a: return data(c,(uint8_t[]){0x11,1,0,2},4);
        case 0x2a4b: return data(c,report_map,sizeof report_map);
        case 0x2a4e: return data(c,(uint8_t[]){protocol},1);
        case 0x2a4d: case 0x2a33: return data(c,(uint8_t[]){held,0,0,0},u==0x2a33?3:4);
        case 0x2a29: return data(c,"EspHub",6);
        case 0x2a24: return data(c,"Stamp-P4X",9);
        case 0x2a50: return data(c,(uint8_t[]){2,0x3a,0x30,0x01,0x10,0,1},7);
        default: return BLE_ATT_ERR_UNLIKELY;
    }
}
#define READ BLE_GATT_CHR_F_READ
#define SEC (READ|BLE_GATT_CHR_F_READ_ENC)
#define NOTIFY (SEC|BLE_GATT_CHR_F_NOTIFY)
#define WRITE (BLE_GATT_CHR_F_WRITE_NO_RSP|BLE_GATT_CHR_F_WRITE_ENC)
#define CHR(id,perm) {.uuid=BLE_UUID16_DECLARE(id),.access_cb=attr,.flags=(perm)}
static const struct ble_gatt_svc_def services[]={
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=BLE_UUID16_DECLARE(0x180a),
     .characteristics=(struct ble_gatt_chr_def[]){CHR(0x2a29,READ),CHR(0x2a24,READ),CHR(0x2a50,READ),{0}}},
    {.type=BLE_GATT_SVC_TYPE_PRIMARY,.uuid=BLE_UUID16_DECLARE(0x1812),
     .characteristics=(struct ble_gatt_chr_def[]){
         CHR(0x2a4a,READ),CHR(0x2a4b,SEC),CHR(0x2a4c,WRITE),CHR(0x2a4e,SEC|WRITE),
         {.uuid=BLE_UUID16_DECLARE(0x2a4d),.access_cb=attr,.flags=NOTIFY,.val_handle=&input_handle,
          .descriptors=(struct ble_gatt_dsc_def[]){
              {.uuid=BLE_UUID16_DECLARE(0x2908),.att_flags=BLE_ATT_F_READ,.access_cb=attr},{0}}},
         {.uuid=BLE_UUID16_DECLARE(0x2a33),.access_cb=attr,.flags=NOTIFY,.val_handle=&boot_handle},
         // Keep the previous service's attribute handles stable on upgrade.
         {.uuid=BLE_UUID16_DECLARE(0x2a4d),.access_cb=attr,.arg=&touch_handle,.flags=NOTIFY,.val_handle=&touch_handle,
          .descriptors=(struct ble_gatt_dsc_def[]){
              {.uuid=BLE_UUID16_DECLARE(0x2908),.att_flags=BLE_ATT_F_READ,.access_cb=attr,.arg=&touch_handle},{0}}},
         {0}}},
    {0}
};
static void clear_link(void) {
    connection_id=0; announce_at=0; touch_sub=false;
    encrypted=false; subscribed=false; boot_sub=false; held=0; protocol=1;
    link=BLE_HS_CONN_HANDLE_NONE;
}
static int gap(struct ble_gap_event *e,void *arg);
static void advertise(void) {
    if(link!=BLE_HS_CONN_HANDLE_NONE) return;
    // A late GAP completion must not try to reconfigure an active advertisement.
    if(ble_gap_adv_active()) {advertising=true;failed=false;return;}
    struct ble_hs_adv_fields adv={0};
    ble_uuid16_t hid=BLE_UUID16_INIT(0x1812);
    adv.flags=BLE_HS_ADV_F_DISC_GEN|BLE_HS_ADV_F_BREDR_UNSUP;
    adv.appearance=0x03c2; adv.appearance_is_present=1;
    adv.uuids16=&hid; adv.num_uuids16=1; adv.uuids16_is_complete=1;
    adv.name=(uint8_t*)MOUSE_NAME; adv.name_len=strlen(MOUSE_NAME); adv.name_is_complete=1;
    struct ble_gap_adv_params params={.conn_mode=BLE_GAP_CONN_MODE_UND,.disc_mode=BLE_GAP_DISC_MODE_GEN,
        .itvl_min=48,.itvl_max=80};
    int rc=ble_gap_adv_set_fields(&adv);
    if(!rc) rc=ble_gap_adv_start(addr_type,NULL,BLE_HS_FOREVER,&params,gap,NULL);
    advertising=rc==0; failed=rc!=0;
    ESP_LOGI(TAG,"advertise %s rc=%d",MOUSE_NAME,rc);
}
static int gap(struct ble_gap_event *e,void *arg) {
    struct ble_gap_conn_desc d;
    switch(e->type) {
    case BLE_GAP_EVENT_CONNECT:
        advertising=false;
        if(e->connect.status) {advertise();break;}
        failed=false;
        clear_link();
        link=e->connect.conn_handle;
        connection_id=(esp_random()&0x7ffffffeU)+1;
        ble_gap_security_initiate(link);
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        if(e->enc_change.conn_handle!=link) break;
        encrypted=!e->enc_change.status && !ble_gap_conn_find(link,&d) && d.sec_state.encrypted;
        if(!encrypted) ble_gap_terminate(link,BLE_ERR_REM_USER_CONN_TERM);
        else if(d.sec_state.bonded)announce_at=now_ms()+1200;
        break;
    case BLE_GAP_EVENT_SUBSCRIBE:
        if(e->subscribe.conn_handle!=link) break;
        if(e->subscribe.attr_handle==input_handle) subscribed=e->subscribe.cur_notify;
        if(e->subscribe.attr_handle==touch_handle) touch_sub=e->subscribe.cur_notify;
        if(e->subscribe.attr_handle==boot_handle) boot_sub=e->subscribe.cur_notify;
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        clear_link(); advertise(); break;
    case BLE_GAP_EVENT_ADV_COMPLETE:
        if(link==BLE_HS_CONN_HANDLE_NONE) advertise();
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        // Only the owner can explicitly authorize a replacement, once, for 60 s.
        uint32_t expiry=atomic_exchange(&replace_until,0);
        if(expiry && (int32_t)(expiry-now_ms())>0 && e->repeat_pairing.conn_handle==link &&
           !ble_gap_conn_find(link,&d) && !ble_store_util_delete_peer(&d.peer_id_addr))
            return BLE_GAP_REPEAT_PAIRING_RETRY;
        return BLE_GAP_REPEAT_PAIRING_IGNORE;
    }
    default: break;
    }
    return 0;
}
static void sync_host(void) {
    if(ble_hs_util_ensure_addr(0)||ble_hs_id_infer_auto(0,&addr_type)) {failed=true;return;}
    advertise();
}
static void reset_host(int reason) {clear_link();advertising=false;ESP_LOGW(TAG,"reset %d",reason);}
static void run_host(void *param) {nimble_port_run();nimble_port_freertos_deinit();}

void mouse_start(void) {
    tx_lock=xSemaphoreCreateMutex();
    if(!tx_lock) {failed=true;return;}
    int init=esp_hosted_bt_controller_init(), enable=esp_hosted_bt_controller_enable();
    ESP_LOGI(TAG,"C6 init=%d enable=%d",init,enable);
    if(nimble_port_init()!=ESP_OK) {failed=true;return;}
    ble_hs_cfg.reset_cb=reset_host;
    ble_hs_cfg.sync_cb=sync_host;
    ble_hs_cfg.store_status_cb=ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap=BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding=1;
    ble_hs_cfg.sm_sc=1;
    ble_hs_cfg.sm_our_key_dist=BLE_SM_PAIR_KEY_DIST_ENC|BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_their_key_dist=BLE_SM_PAIR_KEY_DIST_ENC|BLE_SM_PAIR_KEY_DIST_ID;
    ble_svc_gap_init(); ble_svc_gatt_init(); ble_svc_bas_init();
    ble_svc_bas_battery_level_set(100); // Permanently USB powered.
    if(ble_svc_gap_device_name_set(MOUSE_NAME)||ble_svc_gap_device_appearance_set(0x03c2)
       || ble_gatts_count_cfg(services)||ble_gatts_add_svcs(services)) {failed=true;return;}
    ble_store_config_init();
    nimble_port_freertos_init(run_host);
}
static bool ready(void) {
    return link!=BLE_HS_CONN_HANDLE_NONE && encrypted && (protocol?subscribed:boot_sub);
}
const char *mouse_state(void) {
    if(failed) return "error";
    if(ready()) return "ready";
    if(link!=BLE_HS_CONN_HANDLE_NONE) return encrypted?"subscribing":"pairing";
    return advertising?"advertising":"starting";
}
uint32_t mouse_sent(void) {return sent;}
static bool report(int x,int y,int wheel,int buttons) {
    if(!ready()) return false;
    bool boot=!protocol;
    uint8_t bytes[]={(uint8_t)buttons,(uint8_t)x,(uint8_t)y,(uint8_t)wheel};
    struct os_mbuf *om=ble_hs_mbuf_from_flat(bytes,boot?3:4);
    if(!om||ble_gatts_notify_custom(link,boot?boot_handle:input_handle,om)) return false;
    held=buttons; release_at=esp_timer_get_time()+900000; sent++;
    return true;
}
bool mouse_move(int x,int y,int wheel,int buttons) {
    if(x< -127||x>127||y< -127||y>127||wheel< -127||wheel>127||buttons<0||buttons>7) return false;
    if(!tx_lock || xSemaphoreTake(tx_lock,pdMS_TO_TICKS(100))!=pdTRUE) return false;
    bool ok=report(x,y,wheel,buttons);
    xSemaphoreGive(tx_lock);
    return ok;
}
void allow_repair(void){replace_until=now_ms()+60000;}
uint32_t touch_session(void) {
    return encrypted && protocol && touch_sub && link!=BLE_HS_CONN_HANDLE_NONE ? connection_id : 0;
}
static bool contact_send(uint32_t session,const uint8_t *bytes) {
    unsigned conn=link;
    if(!session||touch_session()!=session)return false;
    struct os_mbuf *om=ble_hs_mbuf_from_flat(bytes,TOUCH_BYTES);
    if(!om||ble_gatts_notify_custom(conn,touch_handle,om))return false;
    sent++;
    return true;
}
// Never replay a press. Release at the last position, then clear the slots.
// On a failed release disconnect this same link to avoid a stuck contact.
bool touch_tap(int x,int y,uint32_t session,uint32_t expected) {
    if(!session||x<0||x>AXIS_MAX||y<0||y>AXIS_MAX||!tx_lock||
       xSemaphoreTake(tx_lock,0)!=pdTRUE)return false;
    uint8_t frame[TOUCH_BYTES];
    contact_frame(frame,x,y,true);
    bool ok=!held && sent==expected && contact_send(session,frame);
    if(ok){
        vTaskDelay(pdMS_TO_TICKS(50));
        contact_frame(frame,x,y,false);
        bool lifted=contact_send(session,frame);
        vTaskDelay(pdMS_TO_TICKS(15));
        bool cleared=contact_send(session,empty_touch);
        ok=lifted&&cleared;
        if(!ok && session==connection_id)ble_gap_terminate(link,BLE_ERR_REM_USER_CONN_TERM);
    }
    xSemaphoreGive(tx_lock);
    return ok;
}
void mouse_release_due(void) {
    uint32_t due=announce_at;
    if(due && (int32_t)(now_ms()-due)>=0 && atomic_compare_exchange_strong(&announce_at,&due,0)){
        if(encrypted&&!touch_sub)ble_svc_gatt_changed(1,0xffff);
    }
    if(!tx_lock||!held||!xSemaphoreTake(tx_lock,0)) return;
    if (held && esp_timer_get_time()>=release_at) report(0,0,0,0);
    xSemaphoreGive(tx_lock);
}
