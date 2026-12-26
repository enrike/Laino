/* SPDX-License-Identifier: GPL-3.0-or-later
 * Smoke-test the actual Linux VST3 bundle, including the controller's native editor.
 */
#include "ports.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/gui/iplugview.h"
#include "base/source/fobject.h"
#include "public.sdk/source/common/memorystream.h"
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#import <Cocoa/Cocoa.h>
#else
#include <X11/Xlib.h>
#endif
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <array>
#include <chrono>
#include <thread>

using namespace Steinberg;
using namespace Steinberg::Vst;
class Host final: public FObject, public IPlugFrame, public IComponentHandler
#if defined(__linux__)
 ,public Linux::IRunLoop
#endif
{
public:
#if defined(__linux__)
 Linux::ITimerHandler* timer=nullptr;
#endif
 int32 restartFlags=0;
 int edits=0;
 tresult PLUGIN_API resizeView(IPlugView* view,ViewRect* r)override{return view->onSize(r);}
#if defined(__linux__)
 tresult PLUGIN_API registerEventHandler(Linux::IEventHandler*,Linux::FileDescriptor)override{return kNotImplemented;}
 tresult PLUGIN_API unregisterEventHandler(Linux::IEventHandler*)override{return kNotImplemented;}
 tresult PLUGIN_API registerTimer(Linux::ITimerHandler* h,Linux::TimerInterval)override{
  if(timer)return kResultFalse;timer=h;h->addRef();return kResultOk;
 }
 tresult PLUGIN_API unregisterTimer(Linux::ITimerHandler* h)override{
  if(timer!=h)return kResultFalse;timer=nullptr;h->release();return kResultOk;
 }
 #endif
 tresult PLUGIN_API beginEdit(ParamID)override{return kResultOk;}
 tresult PLUGIN_API performEdit(ParamID,ParamValue)override{++edits;return kResultOk;}
 tresult PLUGIN_API endEdit(ParamID)override{return kResultOk;}
 tresult PLUGIN_API restartComponent(int32 flags)override{restartFlags|=flags;return kResultOk;}
#if defined(__linux__)
 void pump(Display* display){
  XSync(display,False);
  for(int i=0;i<5;++i){
   std::this_thread::sleep_for(std::chrono::milliseconds(20));
   if(timer)timer->onTimer();
  }
 }
 #endif
 OBJ_METHODS(Host,FObject)
 DEFINE_INTERFACES
  DEF_INTERFACE(IPlugFrame)
#if defined(__linux__)
  DEF_INTERFACE(Linux::IRunLoop)
#endif
  DEF_INTERFACE(IComponentHandler)
 END_DEFINE_INTERFACES(FObject)
 REFCOUNT_METHODS(FObject)
};
#if defined(__linux__)
static void click(Display* display,Window child,Host& host,int x,int y){
 XEvent ev{};ev.xbutton.display=display;ev.xbutton.window=child;ev.xbutton.root=DefaultRootWindow(display);
 ev.xbutton.x=x;ev.xbutton.y=y;ev.xbutton.button=1;ev.xbutton.same_screen=True;
 ev.xbutton.type=ButtonPress;assert(XSendEvent(display,child,False,ButtonPressMask,&ev));
 ev.xbutton.type=ButtonRelease;assert(XSendEvent(display,child,False,ButtonReleaseMask,&ev));
 host.pump(display);
}
#elif defined(_WIN32)
static void pumpNative(){
 auto end=std::chrono::steady_clock::now()+std::chrono::milliseconds(120);
 do{
  MSG msg;while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){TranslateMessage(&msg);DispatchMessageW(&msg);}
  std::this_thread::sleep_for(std::chrono::milliseconds(5));
 }while(std::chrono::steady_clock::now()<end);
}
#elif defined(__APPLE__)
static void pumpNative(){
 [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.12]];
}
#endif
static int test_main(int argc,char** argv){
 if(argc!=2)return 2;
 std::string err;auto module=VST3::Hosting::Module::create(argv[1],err);
 if(!module){std::fprintf(stderr,"Load failed: %s\n",err.c_str());return 1;}
 auto host=owned(new Host);
 const auto& factory=module->getFactory();
 factory.setHostContext(static_cast<IPlugFrame*>(host.get()));
 auto classes=factory.classInfos();assert(classes.size()==1);
 auto component=factory.createInstance<IComponent>(classes[0].ID());assert(component);
 assert(component->initialize(static_cast<IPlugFrame*>(host.get()))==kResultOk);
 FUnknownPtr<IAudioProcessor> audio(component.get());
 FUnknownPtr<IEditController> controller(component.get());
 assert(audio&&controller);
 assert(controller->setComponentHandler(host.get())==kResultOk);
 SpeakerArrangement stereo=SpeakerArr::kStereo;
 assert(audio->setBusArrangements(&stereo,1,&stereo,1)==kResultOk);
 ProcessSetup setup{};setup.processMode=kRealtime;setup.symbolicSampleSize=kSample32;
 setup.maxSamplesPerBlock=1024;setup.sampleRate=48000;
 assert(audio->setupProcessing(setup)==kResultOk);
 component->activateBus(kAudio,kInput,0,true);component->activateBus(kAudio,kOutput,0,true);
 std::array<float,1024> l{},r{},yl{},yr{};float* in[]={l.data(),r.data()};float* out[]={yl.data(),yr.data()};
 AudioBusBuffers ib{},ob{};ib.numChannels=ob.numChannels=2;ib.channelBuffers32=in;ob.channelBuffers32=out;
 ProcessData data{};data.processMode=kRealtime;data.symbolicSampleSize=kSample32;data.numSamples=1024;
 data.numInputs=data.numOutputs=1;data.inputs=&ib;data.outputs=&ob;
 for(int index=0;index<6;++index){
  unsigned n=256u<<index;
  assert(controller->setParamNormalized(P_FFT_SIZE,index/5.)==kResultOk);
  assert(audio->getLatencySamples()==n);
  assert(component->setActive(true)==kResultOk);
  assert(audio->setProcessing(true)==kResultOk);
  // One impulse on L, negative half on R; exact host-reported delay.
  for(unsigned pos=0;pos<16384;pos+=1024){
   l.fill(0);r.fill(0);yl.fill(0);yr.fill(0);
   if(pos==0){l[0]=.5f;r[0]=-.25f;}
   ib.silenceFlags=0;
   assert(audio->process(data)==kResultOk);
   for(unsigned j=0;j<1024;++j){
    float expected=(pos+j==n)?.5f:0;
    assert(std::fabs(yl[j]-expected)<2e-6f);
    assert(std::fabs(yr[j]+.5f*expected)<2e-6f);
   }
  }
  assert(audio->setProcessing(false)==kResultOk);
  assert(component->setActive(false)==kResultOk);
 }
 // Capture a profile in the actual VST3, serialize it, clear and restore.
 assert(controller->setParamNormalized(P_FFT_SIZE,.4)==kResultOk);
 assert(component->setActive(true)==kResultOk);assert(audio->setProcessing(true)==kResultOk);
 assert(controller->setParamNormalized(P_LEARN,1)==kResultOk);
 uint32_t random=1;
 for(int k=0;k<48;++k){
  for(int j=0;j<1024;++j){random=1664525u*random+1013904223u;l[j]=r[j]=.02f*(float(random>>8)/8388608.f-1.f);}
  ib.silenceFlags=0;assert(audio->process(data)==kResultOk);
 }
 assert(controller->setParamNormalized(P_LEARN,0)==kResultOk);
 assert(audio->process(data)==kResultOk);
 MemoryStream saved;assert(component->getState(&saved)==kResultOk&&saved.getSize()>1000);
 assert(controller->setParamNormalized(P_CLEAR,1)==kResultOk);assert(audio->process(data)==kResultOk);
 assert(controller->setParamNormalized(P_CLEAR,0)==kResultOk);assert(audio->process(data)==kResultOk);
 MemoryStream cleared;assert(component->getState(&cleared)==kResultOk&&cleared.getSize()<saved.getSize());
 assert(saved.seek(0,IBStream::kIBSeekSet,nullptr)==kResultOk);
 assert(component->setState(&saved)==kResultOk);assert(audio->process(data)==kResultOk);
 MemoryStream restored;assert(component->getState(&restored)==kResultOk);
 assert(restored.getSize()==saved.getSize()&&!std::memcmp(restored.getData(),saved.getData(),saved.getSize()));
 assert(audio->setProcessing(false)==kResultOk);assert(component->setActive(false)==kResultOk);
 assert(controller->setParamNormalized(P_FFT_SIZE,.8)==kResultOk);
 assert(component->setActive(true)==kResultOk);assert(audio->setProcessing(true)==kResultOk);
 auto view=owned(controller->createView(ViewType::kEditor));assert(view);
 assert(view->setFrame(host.get())==kResultTrue);
 ViewRect rect{};assert(view->getSize(&rect)==kResultOk&&rect.getWidth()==1024&&rect.getHeight()==670);
#if defined(_WIN32)
 HWND parent=CreateWindowExW(0,L"STATIC",L"Laino smoke host",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
     CW_USEDEFAULT,CW_USEDEFAULT,1100,740,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
 assert(parent);
 assert(view->isPlatformTypeSupported(kPlatformTypeHWND)==kResultTrue);
 assert(view->attached(parent,kPlatformTypeHWND)==kResultOk);
 pumpNative();HWND child=GetWindow(parent,GW_CHILD);assert(child);
 UpdateWindow(child);host->restartFlags=0;
 SendMessageW(child,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(45,625));
 SendMessageW(child,WM_LBUTTONUP,0,MAKELPARAM(45,625));pumpNative();
#elif defined(__APPLE__)
 [NSApplication sharedApplication];
 NSWindow* window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,1100,720)
  styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
 assert(window);[window setReleasedWhenClosed:NO];
 NSView* parent=[window contentView];assert(parent);
 assert(view->isPlatformTypeSupported(kPlatformTypeNSView)==kResultTrue);
 assert(view->attached(parent,kPlatformTypeNSView)==kResultOk);
 [window orderFront:nil];pumpNative();
 assert([[parent subviews] count]>=1);
 NSView* child=[[parent subviews] objectAtIndex:0];[child displayIfNeeded];
 host->restartFlags=0;
 NSPoint p=[child convertPoint:NSMakePoint(45,625) toView:nil];
 NSEvent* down=[NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:p modifierFlags:0
  timestamp:0 windowNumber:[window windowNumber] context:nil eventNumber:1 clickCount:1 pressure:1];
 NSEvent* up=[NSEvent mouseEventWithType:NSEventTypeLeftMouseUp location:p modifierFlags:0
  timestamp:0 windowNumber:[window windowNumber] context:nil eventNumber:2 clickCount:1 pressure:0];
 [child mouseDown:down];[child mouseUp:up];pumpNative();
#else
 Display* display=XOpenDisplay(nullptr);assert(display);
 Window parent=XCreateSimpleWindow(display,DefaultRootWindow(display),0,0,1100,720,0,0,0);
 XMapWindow(display,parent);XSync(display,False);
 assert(view->isPlatformTypeSupported(kPlatformTypeX11EmbedWindowID)==kResultTrue);
 assert(view->attached(reinterpret_cast<void*>(static_cast<uintptr_t>(parent)),kPlatformTypeX11EmbedWindowID)==kResultOk);
 host->pump(display);assert(host->timer);
 Window root=0,p=0,*children=nullptr;unsigned count=0;
 assert(XQueryTree(display,parent,&root,&p,&children,&count)&&count>=1);
 Window child=children[0];XFree(children);
 host->restartFlags=0;
 click(display,child,*host,45,625); // select 256 in real native editor
#endif
 assert(controller->getParamNormalized(P_FFT_SIZE)<.01&&audio->getLatencySamples()==256);
 assert((host->restartFlags&kLatencyChanged)&&host->edits>0);
 l.fill(0);r.fill(0);ib.silenceFlags=0;assert(audio->process(data)==kResultOk);
#if defined(__linux__)
 host->pump(display);
#else
 pumpNative();
#endif
 assert(view->removed()==kResultOk);
#if defined(__linux__)
 assert(!host->timer);
 XDestroyWindow(display,parent);XCloseDisplay(display);
#elif defined(_WIN32)
 assert(!IsWindow(child));DestroyWindow(parent);
#elif defined(__APPLE__)
 assert([[parent subviews] count]==0);[window close];[window release];
#endif
 view->setFrame(nullptr);view=nullptr;
 assert(audio->setProcessing(false)==kResultOk);assert(component->setActive(false)==kResultOk);
 controller->setComponentHandler(nullptr);assert(component->terminate()==kResultOk);
 std::puts("VST3 bundle smoke: six impulse/latency checks, profile state round trip, native editor and latency notification passed");
 return 0;
}

int main(int argc,char** argv){
#if defined(__APPLE__)
 @autoreleasepool{return test_main(argc,argv);}
#else
 return test_main(argc,argv);
#endif
}
