// Decoding never depends on polling. Only JPEG presentation can skip frames.
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "driver/jpeg_encode.h"
#include "driver/jpeg_decode.h"
#include "reference.h"
#include "s31_openh264_decoder.h"
#include "airplay.h"
#include "eh_agent.h"
#include "phone.h"

extern const uint8_t small_start[] asm("_binary_bench420_bin_start");
extern const uint8_t small_end[] asm("_binary_bench420_bin_end");
extern const uint8_t full_start[] asm("_binary_bench718_bin_start");
extern const uint8_t full_end[] asm("_binary_bench718_bin_end");
typedef struct {
    uint8_t *bytes;
    size_t count;
    uint32_t generation;
    bool reset;
    int64_t arrival;
} packet_t;
typedef struct { int frames, jpegs, p95, peak, errors; } bench_t;
static bench_t small,full;
static QueueHandle_t packets;
static SemaphoreHandle_t guard;
static jpeg_encoder_handle_t encoder;
static uint8_t *raw,*encoded,*latest;
static size_t current_size;
static uint32_t current_generation;
static int shown_w,shown_h;
static int64_t last_update;
static uint8_t config[1024];
static size_t config_size;
static atomic_bool need_idr=true,active=false,bench_done=false;
static atomic_uint generation=1,received,decoded,dropped,errors,delay_ms,decode_ms,sequence;
static atomic_int width,height;
static uint32_t peak_bytes;
static atomic_uint queued_bytes;
static atomic_uint in_tenths,out_tenths;
static const int max_pixels=1280*960;

// IDF 5.5.4 jpeg_parse_sof_marker requires (width * height) % 8 == 0.
// Duplicate the final UYVY pair on affected even-width inputs. Never crop.
static int jpeg_width(int w,int h) {return (w*h)%8?w+2:w;}
static uint32_t encode(const s31_oh264_frame_t *f) {
    // P4 JPEG hardware consumes packed UYVY. OpenH264 supplies strided I420.
    int w=f->width,h=f->height;
    if(!raw||!encoded||!encoder||w<=0||h<=0||w>2048||h>2048||w*h>max_pixels||((w|h)&1)) return 0;
    int pitch=jpeg_width(w,h);
    for(int y=0;y<h;y++) {
        uint8_t *dst=raw+2*pitch*y;
        uint8_t *luma=f->plane[0]+y*f->stride[0];
        uint8_t *cb=f->plane[1]+(y>>1)*f->stride[1];
        uint8_t *cr=f->plane[2]+(y>>1)*f->stride[2];
        for(int x=0;x<w;x+=2) {
            *dst++=cb[x>>1]; *dst++=luma[x]; *dst++=cr[x>>1]; *dst++=luma[x+1];
        }
        if(pitch!=w)memcpy(dst,dst-4,4);
    }
    jpeg_encode_cfg_t cfg={.width=pitch,.height=h,.src_type=JPEG_ENCODE_IN_FORMAT_YUV422,
        .sub_sample=JPEG_DOWN_SAMPLING_YUV422,.image_quality=78};
    uint32_t n=0;
    if(jpeg_encoder_process(encoder,&cfg,raw,pitch*h*2,encoded,SNAP_MAX,&n)!=ESP_OK) return 0;
    return n>4&&n<=SNAP_MAX&&encoded[0]==0xff&&encoded[1]==0xd8&&encoded[n-2]==0xff&&encoded[n-1]==0xd9?n:0;
}
// Only the built-in synthetic frames are checked. No live image leaves PSRAM here.
static uint32_t picture_adler(const s31_oh264_frame_t *f) {
    uint32_t a=1,b=0;
    for(int i=0;i<3;i++) {
        int w=f->width>>(i!=0),h=f->height>>(i!=0);
        for(int y=0;y<h;y++) {
            const uint8_t *row=f->plane[i]+y*f->stride[i];
            for(int x=0;x<w;x++){a+=row[x];b+=a;}
            a%=65521;b%=65521;
        }
    }
    return (b<<16)|a;
}
// Return mean absolute UYVY error in tenths, after re-decoding a real hardware JPEG.
static int roundtrip(uint32_t n,int w,int h) {
    jpeg_decoder_handle_t d=NULL;
    const jpeg_decode_engine_cfg_t engine={.timeout_ms=500};
    if(jpeg_new_decoder_engine(&engine,&d)!=ESP_OK)return -1;
    size_t cap=0;
    int pitch=((w+15)&~15)*2;
    const jpeg_decode_memory_alloc_cfg_t mem={.buffer_direction=JPEG_DEC_ALLOC_OUTPUT_BUFFER};
    uint8_t *out=jpeg_alloc_decoder_mem(pitch*((h+15)&~15),&mem,&cap);
    const jpeg_decode_cfg_t cfg={.output_format=JPEG_DECODE_OUT_FORMAT_YUV422};
    int value=-1;
    uint32_t bytes=0;
    if(out&&jpeg_decoder_process(d,&cfg,encoded,n,out,cap,&bytes)==ESP_OK&&bytes>=pitch*h){
        uint32_t sum=0;
        for(int y=0;y<h;y++)for(int x=0;x<2*w;x++)sum+=abs(raw[y*2*w+x]-out[y*pitch+x]);
        value=(int)((uint64_t)sum*10/(2*w*h));
    }
    free(out);jpeg_del_decoder_engine(d);
    return value;
}
static bench_t bench(const uint8_t *p,const uint8_t *end,int w,int h) {
    bench_t b={0};
    int times[32]={0},matched=0,index=0,jpeg_error=-1,first_ms=0;
    const uint32_t *ref=w==640?ref420:ref718;
    int count=(w==640?sizeof ref420:sizeof ref718)/sizeof(uint32_t);
    s31_oh264_decoder_t *d=NULL;
    if(s31_oh264_decoder_new(&d)!=ESP_OK){b.errors++;return b;}
    while(end-p>=4 && index<count) {
        uint32_t len;memcpy(&len,p,4);p+=4;
        if(len>(uint32_t)(end-p)) {b.errors++;break;}
        s31_oh264_frame_t frame={0};
        int64_t t=esp_timer_get_time();
        esp_err_t rc=s31_oh264_decoder_decode(d,p,len,&frame);
        int ms=(int)((esp_timer_get_time()-t+999)/1000);
        p+=len;index++;
        if(rc!=ESP_OK||frame.width!=w||frame.height!=h){b.errors++;continue;}
        if(index==1)first_ms=ms;
        int i=b.frames++;
        while(i>0&&times[i-1]>ms) {times[i]=times[i-1];i--;}
        times[i]=ms;
        if(picture_adler(&frame)==ref[index-1])matched++;else b.errors++;
        uint32_t n=encode(&frame);
        if(n) {
            if(!b.jpegs)jpeg_error=roundtrip(n,jpeg_width(w,h),h);
            b.jpegs++;
        }else b.errors++;
        vTaskDelay(2);
    }
    if(index!=count||p!=end||jpeg_error<0||jpeg_error>120)b.errors++;
    if(b.frames) {b.p95=times[(b.frames*95+99)/100-1];b.peak=times[b.frames-1];}
    s31_oh264_decoder_del(d);
    char data[220];
    snprintf(data,sizeof data,"{\"w\":%d,\"h\":%d,\"decoded\":%d,\"jpeg\":%d,\"p95_ms\":%d,\"max_ms\":%d,\"errors\":%d,\"expected\":%d,\"matched\":%d,\"jpeg_mae10\":%d,\"jpeg_w\":%d,\"first_ms\":%d}",w,h,b.frames,b.jpegs,b.p95,b.peak,b.errors,count,matched,jpeg_error,jpeg_width(w,h),first_ms);
    ESP_LOGI("video","Synthetic test %s",data);
    eh_event("phone.bench",data);
    return b;
}
void video_lost(void) {dropped++;need_idr=true;}
void video_config(const uint8_t *p,size_t n) {
    if(!n||n>sizeof config){config_size=0;video_lost();return;}
    if(n!=config_size||memcmp(config,p,n)!=0) {
        memcpy(config,p,n);config_size=n;need_idr=true;
    }
}
void video_frame(const uint8_t *p,size_t n,bool idr) {
    if(!packets||!bench_done||!n) return;
    received++;
    active=true;
    bool reset=need_idr;
    if(reset&&!idr){dropped++;return;}
    size_t pre=idr?config_size:0;
    if(n>2*1024*1024||queued_bytes+n+pre>3*1024*1024) {video_lost();return;}
    packet_t v={.count=n+pre,.generation=generation,.reset=reset,.arrival=esp_timer_get_time()};
    v.bytes=heap_caps_calloc(1,v.count+64,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!v.bytes){video_lost();return;}
    if(pre)memcpy(v.bytes,config,pre);
    memcpy(v.bytes+pre,p,n);
    if(idr)need_idr=false;
    queued_bytes+=v.count;
    if(xQueueSend(packets,&v,pdMS_TO_TICKS(1200))!=pdTRUE) {
        queued_bytes-=v.count;free(v.bytes);video_lost();
    }
}
void video_idle(void) {
    if(!atomic_exchange(&active,false))return;
    generation++;need_idr=true;
    width=0;height=0;
    if(xSemaphoreTake(guard,portMAX_DELAY)==pdTRUE) {
        if(current_size) memset(latest,0,current_size);
        current_size=0;last_update=0;
        xSemaphoreGive(guard);
    }
}
// A non-null reason is a rejection before any HID operation.
const char *video_tap_block(int w,int h,uint32_t stream,uint32_t seq) {
    if(!guard||airplay_state()!=AIRPLAY_STREAMING)return "stream";
    if(!xSemaphoreTake(guard,pdMS_TO_TICKS(30)))return "queue";
    const char *reason=NULL;
    if(!active||!current_size||stream!=generation||stream!=current_generation||
       width!=w||height!=h||shown_w!=w||shown_h!=h||!seq)reason="stream";
    else if(need_idr||uxQueueMessagesWaiting(packets))reason="queue";
    else if(seq!=sequence && ((uint32_t)(sequence-seq)>2 ||
            esp_timer_get_time()-last_update>=1000000))reason="frame";
    xSemaphoreGive(guard);
    return reason;
}
size_t video_snapshot(uint8_t *dest,size_t cap,uint32_t *stream,uint32_t *seq) {
    if(!guard||!active||airplay_state()!=AIRPLAY_STREAMING||!xSemaphoreTake(guard,pdMS_TO_TICKS(40)))return 0;
    size_t n=current_size;
    if(!active||current_generation!=generation||n>cap) n=0;
    if(n){memcpy(dest,latest,n);*stream=current_generation;*seq=sequence;}
    xSemaphoreGive(guard);return n;
}
static void measure(void) {
    static int64_t prev;
    static uint32_t n_in,n_out;
    int64_t now=esp_timer_get_time();
    if(now-prev<2000000) return;
    unsigned r=received,d=decoded;
    in_tenths=(r-n_in)*10000000LL/(now-prev);
    out_tenths=(d-n_out)*10000000LL/(now-prev);
    n_in=r;n_out=d;prev=now;
}
static void worker(void *arg) {
    size_t alloc;
    const jpeg_encode_memory_alloc_cfg_t in={.buffer_direction=JPEG_ENC_ALLOC_INPUT_BUFFER};
    const jpeg_encode_memory_alloc_cfg_t out={.buffer_direction=JPEG_ENC_ALLOC_OUTPUT_BUFFER};
    const jpeg_encode_engine_cfg_t engine={.timeout_ms=350};
    raw=jpeg_alloc_encoder_mem((max_pixels+4096)*2,&in,&alloc);
    encoded=jpeg_alloc_encoder_mem(SNAP_MAX,&out,&alloc);
    latest=heap_caps_malloc(SNAP_MAX,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!raw||!encoded||!latest||jpeg_new_encoder_engine(&engine,&encoder)!=ESP_OK) {
        eh_event("phone.video_error","{\"stage\":\"jpeg-init\"}");vTaskDelete(NULL);return;
    }
    small=bench(small_start,small_end,640,420);
    full=bench(full_start,full_end,1094,718);
    bench_done=true;
    s31_oh264_decoder_t *dec=NULL;
    uint32_t session=0;
    int64_t last_jpeg=0;
    for(;;) {
        packet_t v;
        measure();
        if(!xQueueReceive(packets,&v,pdMS_TO_TICKS(250))) {
            if(dec&&session!=generation){s31_oh264_decoder_del(dec);dec=NULL;}
            continue;
        }
        queued_bytes-=v.count;
        if(v.generation!=generation){free(v.bytes);continue;}
        if(v.reset||v.generation!=session) {
            if(dec)s31_oh264_decoder_del(dec);
            dec=NULL; session=v.generation;last_jpeg=0;
        }
        if(!dec&&s31_oh264_decoder_new(&dec)!=ESP_OK) {
            free(v.bytes);errors++;video_lost();continue;
        }
        s31_oh264_frame_t f={0};
        int64_t t=esp_timer_get_time();
        esp_err_t rc=s31_oh264_decoder_decode(dec,v.bytes,v.count,&f);
        int64_t now=esp_timer_get_time();
        free(v.bytes);
        decode_ms=(now-t+500)/1000;delay_ms=(now-v.arrival+500)/1000;
        if(rc==ESP_OK && session==generation) {
            width=f.width;height=f.height;decoded++;
            // Decode all reference frames. When behind, publish less often.
            if(!uxQueueMessagesWaiting(packets)||now-last_jpeg>=450000||!last_jpeg) {
                last_jpeg=now;
                uint32_t n=encode(&f);
                if(n && xSemaphoreTake(guard,portMAX_DELAY)) {
                    if(session==generation&&active) {
                        memcpy(latest,encoded,n);current_size=n;current_generation=session;
                        shown_w=f.width;shown_h=f.height;
                        last_update=esp_timer_get_time();sequence++;
                        if(n>peak_bytes)peak_bytes=n;
                    }
                    xSemaphoreGive(guard);
                } else errors++;
            }
        } else if(rc!=ESP_ERR_NOT_FINISHED && rc!=ESP_OK) {errors++;need_idr=true;}
        vTaskDelay(2);
    }
}
void video_start(void) {
    guard=xSemaphoreCreateMutex();packets=xQueueCreate(6,sizeof(packet_t));
    if(!guard||!packets||xTaskCreatePinnedToCore(worker,"decoder",49152,NULL,4,NULL,1)!=pdPASS)
        eh_event("phone.video_error","{\"stage\":\"worker-init\"}");
}
bool video_tested(void) {return bench_done;}
int video_status(char *buf,size_t cap) {
    unsigned size=0,peak=0;int age=-1;
    if(guard&&xSemaphoreTake(guard,pdMS_TO_TICKS(25))) {
        size=current_size;peak=peak_bytes;
        if(last_update)age=(int)((esp_timer_get_time()-last_update)/1000);
        xSemaphoreGive(guard);
    }
    bench_t a={0},b={0};
    if(bench_done){a=small;b=full;}
    return snprintf(buf,cap,
        "\"stream\":%u,\"width\":%d,\"height\":%d,\"rx\":%u,\"decoded\":%u,\"lost\":%u,\"errors\":%u,"
        "\"decode_ms\":%u,\"delay_ms\":%u,\"queue\":%u,\"input10\":%u,\"output10\":%u,"
        "\"seq\":%u,\"bytes\":%u,\"peak_bytes\":%u,\"age_ms\":%d,"
        "\"test420\":[%d,%d,%d],\"test718\":[%d,%d,%d]",
        (unsigned)generation,(int)width,(int)height,(unsigned)received,(unsigned)decoded,(unsigned)dropped,(unsigned)errors,
        (unsigned)decode_ms,(unsigned)delay_ms,packets?(unsigned)uxQueueMessagesWaiting(packets):0,
        (unsigned)in_tenths,(unsigned)out_tenths,(unsigned)sequence,size,peak,age,
        a.frames,a.jpegs,a.p95,b.frames,b.jpegs,b.p95);
}
