/* SPDX-License-Identifier: GPL-3.0-or-later
 * Shared native, fixed-size editor. Linux uses X11/Cairo; Windows uses GDI+
 * and macOS Cocoa. Layout, controls, telemetry and artwork are shared.
 */
#define _POSIX_C_SOURCE 200809L
#include "processor.h"
#include "ixi_logo.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <stdbool.h>
typedef void *Cairo;
#if defined(_WIN32) || defined(__APPLE__)
#define LAINO_NATIVE 1
#include "native_ui.h"
#else
typedef void *Surface;
typedef void *Display;
typedef unsigned long Window;
typedef union {
 struct {int type;unsigned long serial;int send_event;Display display;Window win,root,child;unsigned long time;int x,y,rx,ry;unsigned state,button;int same;} mouse;
 long pad[24];
} XEvent;
extern Display XOpenDisplay(const char*);
typedef struct {
 int x,y,width,height,border_width,depth;void *visual;Window root;
 int class_id,bit_gravity,win_gravity,backing_store;
 unsigned long backing_planes,backing_pixel;int save_under;unsigned long colormap;
 int map_installed,map_state;long all_event_masks,your_event_mask,do_not_propagate_mask;
 int override_redirect;void *screen;
} XAttributes;
extern int XGetWindowAttributes(Display,Window,XAttributes*);
extern unsigned long XInternAtom(Display,const char*,int);
extern int XChangeProperty(Display,Window,unsigned long,unsigned long,int,int,const unsigned char*,int);
extern int XMapWindow(Display,Window), XDestroyWindow(Display,Window), XSelectInput(Display,Window,long), XFlush(Display), XCloseDisplay(Display), XNextEvent(Display,XEvent*), XPending(Display), XSetInputFocus(Display,Window,int,unsigned long);
extern unsigned long XLookupKeysym(void*,int);
extern Window XCreateSimpleWindow(Display,Window,int,int,unsigned,unsigned,unsigned,unsigned long,unsigned long);
extern Cairo cairo_create(Surface);
extern Surface cairo_image_surface_create(int,int,int),cairo_xlib_surface_create(Display,Window,void*,int,int);
extern Surface cairo_image_surface_create_from_png_stream(int (*)(void*,unsigned char*,unsigned int),void*);
extern int cairo_surface_status(Surface),cairo_status(Cairo),cairo_surface_write_to_png(Surface,const char*);
extern void cairo_destroy(Cairo),cairo_surface_destroy(Surface),cairo_surface_flush(Surface),cairo_set_source_rgb(Cairo,double,double,double),cairo_set_source_surface(Cairo,Surface,double,double),cairo_paint(Cairo),cairo_move_to(Cairo,double,double),cairo_line_to(Cairo,double,double),cairo_stroke(Cairo),cairo_set_line_width(Cairo,double),cairo_rectangle(Cairo,double,double,double,double),cairo_fill(Cairo),cairo_select_font_face(Cairo,const char*,int,int),cairo_set_font_size(Cairo,double),cairo_show_text(Cairo,const char*);
typedef struct {double x_bearing,y_bearing,width,height,x_advance,y_advance;} Extents;
extern void cairo_text_extents(Cairo,const char*,Extents*);
#endif

#define WIDTH 1024
#define HEIGHT 670
#define PAPER 0xf3f1e9
#define TEXT 0x25332f
#define MUTED 0x687670
#define RULE 0xc7cec2
#define DARK 0x203b39
#define GRID 0x49625c
#define PALE 0xd5e1d8
#define TEAL 0x7ad4bc
#define ACCENT 0x167e70
#define GOLD 0xe7a461
#define ORANGE 0xb86233
#define WHITE 0xffffff

typedef struct {int x,y,w,h;} Rect;
typedef struct {int port,x,y,w;const char *label,*unit;float step;} Slider;
static const Slider sliders[]={
 {P_MIX,680,16,142,"Mix","%",1},
 {P_GAIN,853,16,147,"Output","dB",.5},
 {P_DEPTH,24,189,264,"Reduction","dB",1},
 {P_BIAS,24,242,264,"Sensitivity","dB",.5},
 {P_RESPONSE,24,295,264,"Response","ms",5},
 {P_THRESHOLD,24,429,264,"Threshold / bin","dB",1},
 {P_RATIO,24,482,264,"Ratio","x",.1},
 {P_RANGE,24,535,264,"Range","dB",1},
 {P_CROSS,324,604,314,"Cross texture","%",1}
};
#define SLIDERS (sizeof sliders/sizeof sliders[0])
static const Rect cap={24,117,174,34},clear={206,117,82,34},delta={548,24,104,34},flat={916,373,84,29};
static Rect fft_button(unsigned i){return (Rect){24+(int)i*44,614,42,26};}
static const Rect modes[3]={{24,380,72,33},{98,380,76,33},{176,380,112,33}};
static const char *bandnames[BANDS]={"31","44","63","88","125","177","250","354","500","707","1k","1.4k","2k","2.8k","4k","5.7k","8k","11k","16k"};
typedef struct {
 Processor *p;
 UIWrite write;
 Handle controller;
 UITouch *touch;
#if LAINO_NATIVE
 void *native;
 void (*poll)(void *);
 void *poll_context;
#else
 Display display;
 Window win;
 Surface surface,screen,logo;
#endif
 float val[PORT_COUNT],spectrum[BANDS],post[BANDS],noise[BANDS],atten[BANDS];
 int profile,capturing,result,frames,drag,selected,hover,dirty;
 unsigned active_n;
 float sample_rate;
 int clear_pending,clear_ack;
 uint64_t last, last_meter;
 int meter_subscribed, meter_visible;
} Editor;

#if LAINO_NATIVE
static void rect(Cairo c,double x,double y,double w,double h,unsigned col){if(w>0&&h>0)laino_canvas_rect(c,x,y,w,h,col);}
static void line(Cairo c,double x,double y,double x2,double y2,unsigned col,double width){laino_canvas_line(c,x,y,x2,y2,col,width);}
static void text(Cairo c,int x,int y,int size,int bold,unsigned col,const char *s){laino_canvas_text(c,x,y,size,bold,col,s,0);}
static void right(Cairo c,int x,int y,int size,int bold,unsigned col,const char *s){laino_canvas_text(c,x,y,size,bold,col,s,2);}
static void center(Cairo c,int x,int y,int size,int bold,unsigned col,const char *s){laino_canvas_text(c,x,y,size,bold,col,s,1);}
#else
static void rgb(Cairo c,unsigned v){cairo_set_source_rgb(c,((v>>16)&255)/255.,((v>>8)&255)/255.,(v&255)/255.);}
static void rect(Cairo c,double x,double y,double w,double h,unsigned col){if(w<=0||h<=0)return;rgb(c,col);cairo_rectangle(c,x,y,w,h);cairo_fill(c);}
static void line(Cairo c,double x,double y,double x2,double y2,unsigned col,double width){
 rgb(c,col);cairo_set_line_width(c,width);cairo_move_to(c,x,y);cairo_line_to(c,x2,y2);cairo_stroke(c);
}
static void font(Cairo c,int size,int bold,unsigned col){
 cairo_select_font_face(c,"sans-serif",0,bold?1:0);cairo_set_font_size(c,size);rgb(c,col);
}
static void text(Cairo c,int x,int y,int size,int bold,unsigned col,const char *s){
 font(c,size,bold,col);cairo_move_to(c,x,y);cairo_show_text(c,s);
}
static void right(Cairo c,int x,int y,int size,int bold,unsigned col,const char *s){
 font(c,size,bold,col);Extents ex;cairo_text_extents(c,s,&ex);cairo_move_to(c,x-ex.x_advance,y);cairo_show_text(c,s);
}
static void center(Cairo c,int x,int y,int size,int bold,unsigned col,const char *s){
 font(c,size,bold,col);Extents ex;cairo_text_extents(c,s,&ex);cairo_move_to(c,x-ex.x_advance/2,y);cairo_show_text(c,s);
}
#endif
static int inside(Rect r,int x,int y){return x>=r.x&&x<r.x+r.w&&y>=r.y&&y<r.y+r.h;}
static void button(Cairo c,Rect r,const char *s,int active,int enabled){
 rect(c,r.x,r.y,r.w,r.h,enabled?(active?ACCENT:RULE):0xdfe2d9);
 if(!active)rect(c,r.x+1,r.y+1,r.w-2,r.h-2,PAPER);
 center(c,r.x+r.w/2,r.y+(r.h+10)/2,12,1,enabled?(active?WHITE:TEXT):MUTED,s);
}
static int is_dyn(int port){return port==P_THRESHOLD||port==P_RATIO||port==P_RANGE;}
static int disabled(const Editor *e,int port){
 return is_dyn(port)&&e->val[P_DYN_MODE]<.5f;
}
static void value_str(char *s,size_t n,float v,const char *unit){
 if(!strcmp(unit,"ms")||!strcmp(unit,"%"))snprintf(s,n,"%.0f %s",v,unit);
 else if(!strcmp(unit,"x"))snprintf(s,n,"%.1f:1",v);
 else snprintf(s,n,"%+.1f %s",v,unit);
}
static void slider(Cairo c,const Editor *e,const Slider *s) {
 char v[32];float val=e->val[s->port];
 int enabled=!disabled(e,s->port);
 float t=(val-specs[s->port].lo)/(specs[s->port].hi-specs[s->port].lo);
 int x=s->x,y=s->y,w=s->w;
 text(c,x,y+12,12,1,enabled?TEXT:MUTED,s->label);
 value_str(v,sizeof v,val,s->unit);
 right(c,x+w,y+12,12,0,enabled?TEXT:MUTED,v);
 int thumb=x+5+(int)((w-10)*t+.5f);
 rect(c,x+5,y+29,w-10,2,RULE);
 if(enabled)rect(c,x+5,y+29,thumb-x-5,2,ACCENT);
 rect(c,thumb-4,y+22,8,16,enabled?ACCENT:MUTED);
 if(e->selected==s->port&&enabled)line(c,x,y+43,x+w,y+43,ACCENT,1);
}
static float meter_y(float v){return 310-limit((v+100)/100,0,1)*165;}
static int band_x(int b){return 358+17+b*33;}
static void format_hz(char *buf,size_t n,int b){
 float hz=31.25f*powf(2,b*.5f);
 if(hz<1000)snprintf(buf,n,"%.0f Hz",hz);
 else snprintf(buf,n,"%.2g kHz",hz/1000);
}
#if !LAINO_NATIVE
/* Cairo reads the embedded PNG directly. Original 44x28 pixels, no recolouring. */
static int logo_read(void *ctx,unsigned char *dst,unsigned int n) {
 size_t *at=ctx;
 if(*at>sizeof ixi_png || (size_t)n>sizeof ixi_png-*at)return 10;
 memcpy(dst,ixi_png+*at,n);*at+=n;return 0;
}
static Surface load_logo(void) {
 size_t at=0;
 Surface s=cairo_image_surface_create_from_png_stream(logo_read,&at);
 if(cairo_surface_status(s)){cairo_surface_destroy(s);return NULL;}
 return s;
}
#endif
static void paint(Cairo c,Editor *e) {
 rect(c,0,0,WIDTH,HEIGHT,PAPER);
 text(c,24,40,32,1,TEXT,APP_NAME);
 text(c,26,60,12,0,MUTED,"Spectral processor");
#if LAINO_NATIVE
 laino_canvas_logo(c,164,18);
#else
 if(e->logo){cairo_set_source_surface(c,e->logo,164,18);cairo_paint(c);}
#endif
 button(c,delta,e->val[P_DELTA]>.5f?"Difference on":"Difference",e->val[P_DELTA]>.5f,1);
 for(unsigned i=0;i<SLIDERS;++i)slider(c,e,&sliders[i]);
 line(c,24,78,1000,78,RULE,1);
 line(c,308,99,308,590,RULE,1);

 text(c,24,104,17,1,TEXT,"Noise print");
 int capon=e->val[P_LEARN]>.5f;
 button(c,cap,capon?"Finish capture":"Capture noise",capon,1);
 button(c,clear,"Clear",0,e->profile&&!capon);
 char status[96];
 if(e->capturing)snprintf(status,sizeof status,"Capturing %.1f s",(double)e->frames*(e->active_n/4)/e->sample_rate);
 else if(capon)snprintf(status,sizeof status,"Waiting for audio...");
 else if(e->clear_pending)snprintf(status,sizeof status,"Clear pending...");
 else if(e->result==-1)snprintf(status,sizeof status,"Too short or quiet; %s",e->profile?"print kept":"try again");
 else if(e->profile)snprintf(status,sizeof status,"Noise print ready");
 else snprintf(status,sizeof status,"No noise print");
 rect(c,24,161,7,7,(e->profile||capon)?ACCENT:RULE);
 text(c,40,169,12,0,MUTED,status);
 line(c,24,351,288,351,RULE,1);
 text(c,24,370,17,1,TEXT,"Spectral dynamics");
 const char *m[]={"Off","Gate","Compress"};
 for(int i=0;i<3;++i)button(c,modes[i],m[i],(int)(e->val[P_DYN_MODE]+.5f)==i,1);
 line(c,24,590,288,590,RULE,1);
 text(c,24,607,12,1,TEXT,"FFT size");
 unsigned requested=fft_size(fft_index(e->val[P_FFT_SIZE]));
 snprintf(status,sizeof status,"%.1f ms%s",1000.0*e->active_n/e->sample_rate,requested!=e->active_n?" / pending":"");
 right(c,288,607,12,0,MUTED,status);
 for(unsigned i=0;i<FFT_CHOICES;++i){
  char label[8];snprintf(label,sizeof label,"%u",fft_size(i));
  button(c,fft_button(i),label,requested==fft_size(i),!capon);
 }

 rect(c,324,100,676,255,DARK);
 text(c,342,124,15,1,WHITE,"Spectrum");
 rect(c,534,115,10,9,GRID);text(c,550,124,11,0,PALE,"Input");
 rect(c,625,115,10,9,TEAL);text(c,641,124,11,0,PALE,"Processed");
 line(c,744,120,756,120,GOLD,2);text(c,763,124,11,0,PALE,"Noise print");
 for(int db=0;db>=-100;db-=20) {
  int y=(int)meter_y((float)db);line(c,358,y+.5,985,y+.5,GRID,1);
  char v[14];snprintf(v,sizeof v,"%d",db);right(c,352,y+4,10,0,PALE,v);
 }
 for(int b=0;b<BANDS;++b) {
    int x=band_x(b);
    float y=meter_y(e->spectrum[b]),yp=meter_y(e->post[b]);
    rect(c,x-12,y,24,310-y,GRID);
    rect(c,x-7,yp,14,310-yp,TEAL);
    if(e->profile&&e->noise[b]>-100)line(c,x-11,meter_y(e->noise[b]),x+11,meter_y(e->noise[b]),GOLD,2);
    /* Thin orange marks at top visualize attenuation, independently of EQ. */
    if(e->atten[b]<-.5f)rect(c,x-9,137,18,limit(-e->atten[b]/10,1,6),GOLD);
    if(b%2==0)center(c,x,335,10,0,PALE,bandnames[b]);
 }
 right(c,988,349,10,0,PALE,"dBFS / bin peak");
 text(c,324,393,17,1,TEXT,"Spectral shape");
 button(c,flat,"Flat",0,1);
 int focused=e->hover>=0?e->hover:(e->selected>=P_EQ0&&e->selected<P_LATENCY?e->selected-P_EQ0:-1);
 if(focused>=0&&focused<BANDS){
  char f[24],s[48];format_hz(f,sizeof f,focused);
  snprintf(s,sizeof s,"%s   %+.1f dB",f,e->val[P_EQ0+focused]);
  text(c,324,415,12,0,MUTED,s);
 }else text(c,324,415,12,0,MUTED,"Drag bands to shape  /  right-click to reset");
 const int top=431,mid=494,bot=557;
 text(c,325,435,10,0,MUTED,"+24");
 text(c,335,498,10,0,MUTED,"0");
 text(c,329,560,10,0,MUTED,"-24");
 line(c,358,mid+.5,985,mid+.5,RULE,1);
 for(int b=0;b<BANDS;++b){
  int x=band_x(b);float d=e->val[P_EQ0+b],y=mid-d*(mid-top)/24;
  rect(c,x-14,top,28,bot-top,e->hover==b?0xe0e7dc:0xe9ebe2);
  if(d>0)rect(c,x-11,y,22,mid-y,ACCENT);
  if(d<0)rect(c,x-11,mid,22,y-mid,ORANGE);
  rect(c,x-11,y-2,22,4,TEXT);
  if(e->selected==P_EQ0+b)line(c,x-14,bot+3,x+14,bot+3,ACCENT,1);
  center(c,x,577,10,0,MUTED,bandnames[b]);
 }
 line(c,324,590,1000,590,RULE,1);
 text(c,662,616,12,0,MUTED,"Cross-match the two channel spectra");
 text(c,662,633,12,0,MUTED,"to create a shared spectral texture.");
 line(c,24,649,1000,649,RULE,1);
 text(c,24,663,10,0,MUTED,"Right-click sliders to restore defaults");
 right(c,1000,663,10,0,MUTED,"v0.4");
}
static void sync(Editor *e) {
 Telemetry *v=&e->p->view;
 e->active_n=atom_load_u(&v->fft_n);if(!valid_fft(e->active_n))e->active_n=FFT_DEFAULT;
 e->sample_rate=atom_load_f(&v->sample_rate);if(e->sample_rate<8000)e->sample_rate=48000;
 e->profile=atom_load_i(&v->valid);e->capturing=atom_load_i(&v->capturing);
 e->result=atom_load_i(&v->result);e->frames=atom_load_i(&v->frames);
 for(unsigned b=0;b<BANDS;++b) {
    e->spectrum[b]=atom_load_f(&v->meter_in[b]);e->post[b]=atom_load_f(&v->meter_out[b]);
    e->noise[b]=atom_load_f(&v->meter_noise[b]);e->atten[b]=atom_load_f(&v->meter_gain[b]);
 }
}
static void touch(Editor *e,int port,int grabbed){if(e->touch&&e->touch->touch)e->touch->touch(e->touch->handle,(uint32_t)port,grabbed!=0);}
static void set(Editor *e,int port,float v) {
 v=safe_control(port,v);e->val[port]=v;e->dirty=1;
 if(e->write)e->write(e->controller,(uint32_t)port,sizeof v,0,&v);
}
static void edit(Editor *e,int port,float v) {
 touch(e,port,1);set(e,port,v);touch(e,port,0);e->selected=port;
}
static void finish_drag(Editor *e){if(e->drag>=0)touch(e,e->drag,0);e->drag=-1;}
static void begin_drag(Editor *e,int port){
 if(e->drag!=port){finish_drag(e);e->drag=e->selected=port;touch(e,port,1);}
}
static const Slider *slider_at(int x,int y){
 for(unsigned i=0;i<SLIDERS;++i)if(inside((Rect){sliders[i].x,sliders[i].y+17,sliders[i].w,26},x,y))return &sliders[i];
 return NULL;
}
static int band_at(int x,int y){
 if(x<358||x>=985||y<428||y>560)return -1;
 int b=(x-358)/33;return b<BANDS?b:-1;
}
static void slider_drag(Editor *e,const Slider *s,int x){
 float t=limit((float)(x-s->x-5)/(s->w-10),0,1);
 float v=specs[s->port].lo+t*(specs[s->port].hi-specs[s->port].lo);
 set(e,s->port,roundf(v/s->step)*s->step);
}
static void shape_drag(Editor *e,int b,int y){
 float v=limit((494-y)*24.0f/63,-24,24);
 begin_drag(e,P_EQ0+b);set(e,P_EQ0+b,roundf(v*2)/2);
}
static void pointer(Editor *e,int type,int x,int y,unsigned button_id){
 e->dirty=1;e->hover=band_at(x,y);
 if(type==5){finish_drag(e);return;}
 const Slider *s=slider_at(x,y);
 if(type==6) {
    if(e->drag>=P_EQ0&&e->drag<P_LATENCY){
        int b=band_at(x,(int)limit(y,431,557));if(b>=0)shape_drag(e,b,y);
    }else if(e->drag>=0)for(unsigned i=0;i<SLIDERS;++i)if(sliders[i].port==e->drag)slider_drag(e,&sliders[i],x);
    return;
 }
 if(type!=4)return;
 if(button_id==4||button_id==5||button_id==3){
    int port=s?s->port:e->hover>=0?P_EQ0+e->hover:-1;
    if(port>=0&&!disabled(e,port)){
       float step=s?s->step:.5f;
       edit(e,port,button_id==3?specs[port].def:e->val[port]+(button_id==4?step:-step));
    }
    return;
 }
 if(button_id!=1)return;
 if(inside(cap,x,y)){edit(e,P_LEARN,e->val[P_LEARN]>.5f?0:1);return;}
 if(inside(clear,x,y)&&e->profile&&e->val[P_LEARN]<.5f&&!e->clear_pending){
    e->clear_ack=atom_load_i(&e->p->view.clear_ack);e->clear_pending=1;edit(e,P_CLEAR,1);return;
 }
 if(inside(delta,x,y)){edit(e,P_DELTA,e->val[P_DELTA]>.5f?0:1);return;}
 for(unsigned i=0;i<FFT_CHOICES;++i)if(inside(fft_button(i),x,y)){
   if(e->val[P_LEARN]<.5f)edit(e,P_FFT_SIZE,(float)fft_size(i));
   return;
 }
 if(inside(flat,x,y)){for(int b=0;b<BANDS;++b)edit(e,P_EQ0+b,0);e->selected=-1;return;}
 for(int i=0;i<3;++i)if(inside(modes[i],x,y)){edit(e,P_DYN_MODE,i);return;}
 if(s&&!disabled(e,s->port)){begin_drag(e,s->port);slider_drag(e,s,x);return;}
 if(e->hover>=0)shape_drag(e,e->hover,y);
}
static void key(Editor *e,unsigned long sym) {
 if(sym==0xff1b){finish_drag(e);e->selected=-1;return;}
 int port=e->selected;if(port<P_DEPTH||port>=P_LATENCY||disabled(e,port))return;
 float step=0;
 for(unsigned i=0;i<SLIDERS;++i)if(sliders[i].port==port)step=sliders[i].step;
 if(port>=P_EQ0)step=.5f;
 if(step==0)return;
 if(sym==0xff50||sym==0xff08)edit(e,port,specs[port].def);
 else if(sym==0xff51||sym==0xff54)edit(e,port,e->val[port]-step);
 else if(sym==0xff52||sym==0xff53)edit(e,port,e->val[port]+step);
}
static void init_values(Editor *e,Processor *p){
 e->p=p;e->drag=e->selected=e->hover=-1;
#if !LAINO_NATIVE
 e->logo=load_logo();
#endif
 /* Host delivers current controls via port_event; defaults suffice until then.
    Avoid reading the host's raw port pointers on the UI thread. */
 for(unsigned i=0;i<PORT_COUNT;++i)e->val[i]=specs[i].def;
 sync(e);e->dirty=1;
}
static void draw(Editor *e) {
#if LAINO_NATIVE
 if(e->native)laino_native_invalidate(e->native);
#else
 Cairo c=cairo_create(e->surface);paint(c,e);cairo_destroy(c);
 if(e->screen){
    c=cairo_create(e->screen);cairo_set_source_surface(c,e->surface,0,0);cairo_paint(c);cairo_destroy(c);
    cairo_surface_flush(e->screen);XFlush(e->display);
 }
#endif
}
/* Every active view owns one subscription; heartbeat also covers cached UIs. */
static void meter_subscription(Editor *e,int active) {
 if(active==e->meter_subscribed)return;
 e->meter_subscribed=active;
 if(active){
    atom_inc_u(&e->p->view.meter_viewers);
    atom_inc_u(&e->p->view.meter_epoch);
 }else atom_dec_u(&e->p->view.meter_viewers);
}
static int idle(Handle h) {
 Editor *e=h;
#if !LAINO_NATIVE
 if(!e->win)return 1;
 while(XPending(e->display)){
    XEvent event;XNextEvent(e->display,&event);
    int type=event.mouse.type;
    if(type==17){e->win=0;meter_subscription(e,0);return 1;}
    if(type==4){XSetInputFocus(e->display,e->win,2,0);}
    if(type>=4&&type<=6)pointer(e,type,event.mouse.x,event.mouse.y,event.mouse.button);
    if(type==2)key(e,XLookupKeysym(&event,0));
    if(type==12)e->dirty=1;
    if(type==8){e->hover=-1;e->dirty=1;}
 }
#endif
 if(e->clear_pending&&atom_load_i(&e->p->view.clear_ack)!=e->clear_ack){
    e->clear_pending=0;edit(e,P_CLEAR,0);
 }
#if LAINO_NATIVE
 uint64_t now=laino_native_millis();
#else
 struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);
 uint64_t now=(uint64_t)t.tv_sec*1000+t.tv_nsec/1000000;
#endif
 if(now-e->last_meter>=500){
    e->last_meter=now;
#if LAINO_NATIVE
    e->meter_visible=laino_native_visible(e->native);
#else
    XAttributes attributes;
    e->meter_visible=e->win&&XGetWindowAttributes(e->display,e->win,&attributes)&&attributes.map_state==2;
#endif
    meter_subscription(e,e->meter_visible);
    if(e->meter_visible)atom_inc_u(&e->p->view.meter_epoch);
 }
 if(!e->meter_visible)return 0;
 if(e->dirty||now-e->last>=40){sync(e);draw(e);e->dirty=0;e->last=now;}
 return 0;
}
#if LAINO_NATIVE
static void native_paint(void *h,NativeCanvas c){paint(c,(Editor*)h);}
static void native_pointer(void *h,int t,int x,int y,unsigned b){pointer((Editor*)h,t,x,y,b);}
static void native_key(void *h,unsigned long sym){key((Editor*)h,sym);}
static void native_leave(void *h){Editor *e=h;e->hover=-1;e->dirty=1;}
static void native_tick(void *h){Editor *e=h;if(e->poll)e->poll(e->poll_context);else idle(e);}
static const NativeCallbacks native_callbacks={native_paint,native_pointer,native_key,native_leave,native_tick};
void laino_ui_set_poll(Handle h,void (*poll)(void*),void *context){Editor *e=h;if(e){e->poll=poll;e->poll_context=context;}}
#endif
static void cleanup(Handle h) {
 Editor *e=h;if(!e)return;meter_subscription(e,0);finish_drag(e);
 if(e->clear_pending)set(e,P_CLEAR,0);
#if LAINO_NATIVE
 if(e->native)laino_native_close(e->native);
#else
 if(e->screen)cairo_surface_destroy(e->screen);
 if(e->logo)cairo_surface_destroy(e->logo);
 if(e->surface)cairo_surface_destroy(e->surface);
 if(e->display){if(e->win)XDestroyWindow(e->display,e->win);XCloseDisplay(e->display);}
#endif
 free(e);
}
static Handle instantiate_ui(const UIDescriptor *desc,const char *uri,const char *path,UIWrite write,Handle ctrl,Handle *widget,Features fs) {
 (void)desc;(void)path;
 Processor *p=feature(fs,LV "ext/instance-access");
#if LAINO_NATIVE
 void *parent=feature(fs,LV "extensions/ui#parent");
#else
 Window parent=(Window)(uintptr_t)feature(fs,LV "extensions/ui#parent");
#endif
 if(!p||!parent||!write||!widget||!uri||strcmp(uri,PLUGIN_URI))return NULL;
 Editor *e=calloc(1,sizeof *e);if(!e)return NULL;
 init_values(e,p);e->write=write;e->controller=ctrl;
 e->touch=feature(fs,LV "extensions/ui#touch");
#if LAINO_NATIVE
 e->native=laino_native_open(parent,e,&native_callbacks,WIDTH,HEIGHT,ixi_png,sizeof ixi_png);
 if(!e->native){cleanup(e);return NULL;}
 *widget=laino_native_widget(e->native);
#else
 e->display=XOpenDisplay(NULL);if(!e->display){cleanup(e);return NULL;}
 e->win=XCreateSimpleWindow(e->display,parent,0,0,WIDTH,HEIGHT,0,0,PAPER);
 if(!e->win){cleanup(e);return NULL;}
 unsigned long xembed=XInternAtom(e->display,"_XEMBED_INFO",0),embed_info[2]={0,1};
 if(xembed)XChangeProperty(e->display,e->win,xembed,xembed,32,0,(const unsigned char*)embed_info,2);
 /* KeyPress, ButtonPress/Release, Leave, PointerMotion, Exposure. */
 XSelectInput(e->display,e->win,1|4|8|32|64|32768|131072);
 e->surface=cairo_image_surface_create(1,WIDTH,HEIGHT);
 XAttributes attributes;
 if(!XGetWindowAttributes(e->display,e->win,&attributes)){cleanup(e);return NULL;}
 e->screen=cairo_xlib_surface_create(e->display,e->win,attributes.visual,WIDTH,HEIGHT);
 if(cairo_surface_status(e->surface)||cairo_surface_status(e->screen)){cleanup(e);return NULL;}
 *widget=(Handle)(uintptr_t)e->win;
#endif
 UIResize *resize=feature(fs,LV "extensions/ui#resize");
 if(resize&&resize->ui_resize)resize->ui_resize(resize->handle,WIDTH,HEIGHT);
#if LAINO_NATIVE
 draw(e);
#else
 XMapWindow(e->display,e->win);XFlush(e->display);
#endif
 e->meter_visible=1;meter_subscription(e,1);
 return e;
}
static void port_event(Handle h,uint32_t port,uint32_t size,uint32_t format,const void *data){
 Editor *e=h;
 if(port<P_LEARN||port>=PORT_COUNT||port==P_LATENCY||size!=4||format||!data)return;
 float v;memcpy(&v,data,4);e->val[port]=safe_control(port,v);e->dirty=1;
}
static const IdleInterface iface={idle};
static const void *extra_ui(const char *s){return !strcmp(s,LV "extensions/ui#idleInterface")?&iface:NULL;}
static const UIDescriptor descriptor={UI_URI,instantiate_ui,cleanup,port_event,extra_ui};
EXPORT const UIDescriptor *lv2ui_descriptor(uint32_t i){return i?NULL:&descriptor;}

#if defined(PREVIEW) && !LAINO_NATIVE
/* Renders the actual UI drawing code with illustrative meter data. */
static void fake_write(Handle h,uint32_t p,uint32_t n,uint32_t f,const void *v){
 (void)h;(void)p;(void)n;(void)f;(void)v;
}
int main(int argc,char **argv){
 if(argc!=2)return 2;
 Processor *p=calloc(1,sizeof *p);if(!p)return 1;
 p->rate=48000;atom_init_u(&p->view.fft_n,FFT_DEFAULT);atom_init_f(&p->view.sample_rate,48000);
 Editor e={0};init_values(&e,p);e.write=fake_write;
 if(!e.logo)return 6;
 e.profile=1;e.val[P_DEPTH]=24;e.val[P_BIAS]=3;e.val[P_DYN_MODE]=2;
 e.val[P_EQ0+1]=-3;e.val[P_EQ0+2]=-6;e.val[P_EQ0+3]=-3;
 e.val[P_EQ0+9]=2;e.val[P_EQ0+10]=4;e.val[P_EQ0+11]=3;e.val[P_EQ0+12]=1.5f;e.val[P_EQ0+17]=-2;
 for(int b=0;b<BANDS;++b){
    e.spectrum[b]=-20-2.25f*b+9*sinf(1.47f*b);e.noise[b]=-48-1.6f*b+5*cosf(.8f*b);
    e.post[b]=e.spectrum[b]-(b>9?9:4)+2*sinf(.6f*b);e.atten[b]=e.post[b]-e.spectrum[b];
 }
 /* Input tests against the actual hit regions and edit handlers. */
 pointer(&e,4,band_x(10),431,1);pointer(&e,5,band_x(10),431,1);
 if(e.val[P_EQ0+10]!=24)return 3;
 pointer(&e,4,band_x(10),494,3);if(e.val[P_EQ0+10]!=0)return 4;
 e.val[P_EQ0+10]=4;
 pointer(&e,4,25+5,220,1);pointer(&e,5,25+5,220,1);
 if(e.val[P_DEPTH]>1)return 5;
 e.val[P_DEPTH]=24;e.selected=e.hover=-1;
 pointer(&e,4,fft_button(1).x+10,625,1);if(e.val[P_FFT_SIZE]!=512)return 7;
 e.val[P_FFT_SIZE]=FFT_DEFAULT;e.selected=e.hover=-1;
 e.surface=cairo_image_surface_create(1,WIDTH,HEIGHT);draw(&e);
 int res=cairo_surface_write_to_png(e.surface,argv[1]);
 cairo_surface_destroy(e.surface);cairo_surface_destroy(e.logo);free(p);return res?1:0;
}
#endif
