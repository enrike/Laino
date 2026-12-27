/* SPDX-License-Identifier: GPL-3.0-or-later
 * X11 host smoke test: real LV2 UI instance inside an X11 parent.
 * Run under Xvfb (or an existing X11 display).
 */
#define _POSIX_C_SOURCE 200809L
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <assert.h>
#include <dlfcn.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../src/abi.h"
#undef Complex /* X11 defines this name as a polygon shape. */
#include "../src/processor.h"

typedef const Descriptor *(*GetDSP)(uint32_t);
typedef const UIDescriptor *(*GetUI)(uint32_t);
static float values[PORT_COUNT], in[2][1024], out[2][1024];
static int width,height,writes;
static void write_port(Handle ctrl,uint32_t port,uint32_t size,uint32_t format,const void *data) {
 (void)ctrl;
 assert(port>=P_LEARN&&port<PORT_COUNT&&port!=P_LATENCY&&size==4&&format==0);
 memcpy(&values[port],data,4);writes++;
}
static int resize_ui(Handle h,int w,int ht){(void)h;width=w;height=ht;return 0;}
static void pause_ms(int ms){struct timespec t={ms/1000,(ms%1000)*1000000L};nanosleep(&t,NULL);}
static void pump(Display *display,const IdleInterface *idle,Handle ui) {
 XSync(display,False);
 for(int i=0;i<4;i++){pause_ms(20);assert(idle->idle(ui)==0);}
}
static void click(Display *display,Window child,const IdleInterface *idle,Handle ui,int x,int y,int button) {
 XEvent ev={0};ev.xbutton.display=display;ev.xbutton.window=child;
 ev.xbutton.root=DefaultRootWindow(display);ev.xbutton.same_screen=True;
 ev.xbutton.x=x;ev.xbutton.y=y;ev.xbutton.button=button;
 ev.xbutton.type=ButtonPress;
 assert(XSendEvent(display,child,False,ButtonPressMask,&ev));
 ev.xbutton.type=ButtonRelease;
 assert(XSendEvent(display,child,False,ButtonReleaseMask,&ev));
 pump(display,idle,ui);
}
int main(void) {
 void *dlib=dlopen("./Laino.lv2/processor.so",RTLD_NOW|RTLD_LOCAL);
 void *ulib=dlopen("./Laino.lv2/editor.so",RTLD_NOW|RTLD_LOCAL);
 if(!dlib||!ulib){fprintf(stderr,"Could not load bundle: %s\n",dlerror());return 1;}
 GetDSP getd;GetUI getu;void *symbol;
 symbol=dlsym(dlib,"lv2_descriptor");memcpy(&getd,&symbol,sizeof getd);
 symbol=dlsym(ulib,"lv2ui_descriptor");memcpy(&getu,&symbol,sizeof getu);
 assert(getd&&getu);
 const Descriptor *d=getd(0);const UIDescriptor *u=getu(0);
 assert(d&&u);
 Handle dsp=d->instantiate(d,48000,"./Laino.lv2/",NULL);assert(dsp);
 for(int k=0;k<PORT_COUNT;k++)values[k]=specs[k].def;
 for(int k=0;k<2;k++){
  d->connect_port(dsp,k,in[k]);d->connect_port(dsp,k+2,out[k]);
 }
 for(int k=P_LEARN;k<PORT_COUNT;k++)d->connect_port(dsp,k,&values[k]);
 d->activate(dsp);
 Display *display=XOpenDisplay(NULL);assert(display);
 Window parent=XCreateSimpleWindow(display,DefaultRootWindow(display),0,0,1100,720,0,0,0);
 XMapWindow(display,parent);XSync(display,False);
 UIResize rs={NULL,resize_ui};
 Feature parentf={LV "extensions/ui#parent",(void*)(uintptr_t)parent};
 Feature instf={LV "ext/instance-access",dsp};
 Feature resizef={LV "extensions/ui#resize",&rs};
 Feature idlef={LV "extensions/ui#idleInterface",NULL};
 const Feature *features[]={&parentf,&instf,&resizef,&idlef,NULL};
 Handle widget=NULL;
 Handle ui=u->instantiate(u,PLUGIN_URI,"./Laino.lv2/",write_port,NULL,&widget,features);
 assert(ui&&widget&&width==1024&&height==670);
 assert(atom_load_u(&((Processor*)dsp)->view.meter_viewers)==1);
 Window child=(Window)(uintptr_t)widget;
 const IdleInterface *idle=u->extension_data(LV "extensions/ui#idleInterface");assert(idle);
 pump(display,idle,ui);
 XWindowAttributes attr;
 assert(XGetWindowAttributes(display,child,&attr)&&attr.width==1024&&attr.height==670&&attr.map_state==IsViewable);
 /* Rendered logo region must contain orange pixels, not just white canvas. */
 XImage *image=XGetImage(display,child,164,18,44,28,AllPlanes,ZPixmap);assert(image);
 unsigned orange=0;
 for(int y=0;y<28;y++)for(int x=0;x<44;x++){
  unsigned long pix=XGetPixel(image,x,y);
  XColor col={.pixel=pix};
  XQueryColor(display,attr.colormap,&col);
  if(col.red>60000&&col.green>20000&&col.green<32000&&col.blue<2000)orange++;
 }
 XDestroyImage(image);assert(orange>200);
 /* Slider and spectral shape controls transmit values to the host. */
 click(display,child,idle,ui,30,219,1);assert(values[P_DEPTH]<1);
 click(display,child,idle,ui,30,219,3);assert(values[P_DEPTH]==specs[P_DEPTH].def);
 click(display,child,idle,ui,705,431,1);assert(values[P_EQ0+10]==24);
 click(display,child,idle,ui,705,494,3);assert(values[P_EQ0+10]==0);
 click(display,child,idle,ui,230,396,1);assert(values[P_DYN_MODE]==2);
 click(display,child,idle,ui,55,396,1);assert(values[P_DYN_MODE]==0);
 click(display,child,idle,ui,591,40,1);assert(values[P_DELTA]==1);
 click(display,child,idle,ui,591,40,1);assert(values[P_DELTA]==0);
 /* Capture and clear using the actual GUI and connected audio callback. */
 click(display,child,idle,ui,100,134,1);assert(values[P_LEARN]==1);
 for(int b=0;b<64;b++){
  for(int j=0;j<1024;j++)in[0][j]=in[1][j]=.03f*sinf(6.2831853f*60*(b*1024+j)/48000.f);
  d->run(dsp,1024);
 }
 pump(display,idle,ui);
 click(display,child,idle,ui,100,134,1);assert(values[P_LEARN]==0);
 d->run(dsp,1024);pump(display,idle,ui);
 click(display,child,idle,ui,250,134,1);assert(values[P_CLEAR]==1);
 d->run(dsp,1024);pump(display,idle,ui);assert(values[P_CLEAR]==0);
 assert(writes>=12&&values[P_LATENCY]==4096);
 /* FFT selection is a new, appended optional input port. */
 click(display,child,idle,ui,45,625,1);assert(values[P_FFT_SIZE]==256);
 d->run(dsp,1024);pump(display,idle,ui);assert(values[P_LATENCY]==256);
 click(display,child,idle,ui,221,625,1);assert(values[P_FFT_SIZE]==4096);
 d->run(dsp,1024);pump(display,idle,ui);assert(values[P_LATENCY]==4096);
 u->cleanup(ui);
 assert(atom_load_u(&((Processor*)dsp)->view.meter_viewers)==0);
 XDestroyWindow(display,parent);XCloseDisplay(display);
 d->deactivate(dsp);d->cleanup(dsp);dlclose(ulib);dlclose(dlib);
 puts("X11 embedded UI: logo, port interaction, capture, clear, resize and idle passed");
 return 0;
}
