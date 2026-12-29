"""Run the board's actual touch code with a fake BLE transport and clock."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
main=Path(__file__).resolve().parent.parent/'main'
src=(main/'mouse.c').read_text()
operation=src[src.index('bool touch_tap('):src.index('void mouse_release_due(')]
code=r'''
#include <assert.h>
#include <string.h>
#include "touch.h"
#define pdTRUE 1
#define pdMS_TO_TICKS(t) (t)
#define BLE_ERR_REM_USER_CONN_TERM 19
static int tx_lock=1,link=42,held,dropped=-1,notices,disconnects,changed;
static uint32_t sent, connection_id=17;
static const uint8_t empty_touch[TOUCH_BYTES]={0};
static uint8_t recorded[3][TOUCH_BYTES];
static bool xSemaphoreTake(int lock,int timeout){assert(!timeout);return lock==1;}
static void xSemaphoreGive(int lock){assert(lock==1);}
static void vTaskDelay(int ms){assert(ms==50||ms==15);if(changed)connection_id++;}
static void ble_gap_terminate(int l,int reason){assert(l==42&&reason==19);disconnects++;}
static bool contact_send(uint32_t session,const uint8_t *bytes){
 if(session!=connection_id)return false;
 assert(notices<3);
 memcpy(recorded[notices],bytes,TOUCH_BYTES);
 if(notices++==dropped)return false;
 sent++;return true;
}
'''
test=r'''
int main(void){
 const uint8_t map[]={TOUCH_MAP};
 assert(sizeof(map)==137);
 int u=3123,v=6172;
 assert(!touch_map(720,332,0,&u,&v)&&!touch_map(332,720,90,&u,&v));
 assert(touch_map(720,332,90,&u,&v)&&u==3828&&v==3123);
 assert(touch_map(720,332,270,&u,&v)&&u==3123&&v==6172);
 for(int i=0;i<=10000;i++){
  notices=0;int x=i,y=10000-i;
  uint32_t expected=sent;
  assert(touch_map(332,720,0,&x,&y));
  assert(touch_tap(x,y,17,expected)&&notices==3&&sent==expected+3);
  assert(!touch_tap(x,y,17,expected)); // stale, no replay
  for(int k=0;k<2;k++){
   uint8_t *r=recorded[k];
   assert(r[0]==1-k&&r[1]==1&&r[12]==1);
   assert((r[2]+256*r[3])==x&&(r[4]+256*r[5])==y);
   assert(!memcmp(r+6,empty_touch,6));
  }
  assert(!memcmp(recorded[2],empty_touch,13));
 }
 notices=0;
 assert(!touch_tap(0,1,0,sent)&&!touch_tap(0,1,16,sent));
 assert(!touch_tap(10001,0,17,sent)&&!touch_tap(0,-1,17,sent));
 held=1;assert(!touch_tap(5000,5000,17,sent));held=0;
 assert(!notices);
 for(int k=0;k<3;k++){
  notices=disconnects=0;dropped=k;
  assert(!touch_tap(0,0,17,sent));
  assert(notices==(k?3:1));assert(disconnects==(k?1:0));
 }
 notices=disconnects=0;dropped=-1;changed=1;
 assert(!touch_tap(20,0,17,sent)&&notices==1&&!disconnects);
 return 0;
}
'''
with TemporaryDirectory() as tmp:
    c=Path(tmp)/'reports.c'
    c.write_text(code+operation+test)
    subprocess.run(['cc','-std=c11','-I',str(main),'-Wall','-Wextra','-Werror',str(c),'-o',str(c.with_suffix(''))],check=True)
    subprocess.run([str(c.with_suffix(''))],check=True)
print('PASS 10,001 coordinate pairs, rotation, stale request, hold, send failures, interrupted link')

# Compile the same stream predicate and pre-dispatch checks as the app.
video=(main/'video.c').read_text()
gate=video[video.index('const char *video_tap_block('):video.index('size_t video_snapshot(')]
web=(main/'web.c').read_text()
checks=web[web.index('    const char *reason=NULL;',web.index('static esp_err_t tap(')):web.index('    if(reason){',web.index('static esp_err_t tap('))]
gate_test=r'''
#include <assert.h>
#include <string.h>
#include <stdint.h>
#define pdMS_TO_TICKS(t) (t)
#define AIRPLAY_STREAMING 1
static int guard=1,state=1,locked,active=1,current_size=1000,packets,need_idr;
static int width=332,height=720,shown_w=332,shown_h=720;
static uint32_t generation=11,current_generation=11,sequence=42;
static int64_t now=5000000,last_update=4800000;
static int airplay_state(void){return state;}
static int xSemaphoreTake(int g,int ms){assert(g&&ms==30);return !locked;}
static void xSemaphoreGive(int g){assert(g&&!locked);}
static int uxQueueMessagesWaiting(int q){return q;}
static int64_t esp_timer_get_time(void){return now;}
static uint32_t mouse_sent(void){return 78;}
static uint32_t touch_session(void){return 17;}
''' + gate + r'''
static const char *check(uint32_t session,uint32_t reports,uint32_t ts,uint32_t seq){
  int w=332,h=720,stream=11;
''' + checks + r'''
  return reason;
}
#define REASON(want,...) assert(!strcmp(want,check(__VA_ARGS__)))
int main(void){
  assert(!check(17,78,2600,40));
  REASON("link",19,78,5000,42);
  REASON("reports",17,75,5000,42);
  REASON("tick",17,78,2599,42);
  REASON("frame",17,78,5000,39);
  REASON("frame",17,78,5000,43);
  last_update=4000000;REASON("frame",17,78,5000,41);
  assert(!check(17,78,5000,42));
  packets=1;REASON("queue",17,78,5000,42);packets=0;
  need_idr=1;REASON("queue",17,78,5000,42);need_idr=0;
  locked=1;REASON("queue",17,78,5000,42);locked=0;
  state=0;REASON("stream",17,78,5000,42);state=1;
  shown_w=720;REASON("stream",17,78,5000,42);shown_w=332;
  generation=12;REASON("stream",17,78,5000,42);generation=11;
  assert(!check(17,78,5000,42));
  return 0;
}
'''
with TemporaryDirectory() as tmp:
    c=Path(tmp)/'gate.c'
    c.write_text(gate_test)
    subprocess.run(['cc','-std=c11','-Wall','-Wextra','-Werror',str(c),'-o',str(c.with_suffix(''))],check=True)
    subprocess.run([str(c.with_suffix(''))],check=True)
print('PASS pre-dispatch rejection reasons, video age, drift and queue boundaries')
