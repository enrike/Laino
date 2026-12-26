/* SPDX-License-Identifier: GPL-3.0-or-later
 * Smoke-test the actual Linux VST3 bundle, including the controller's native editor.
 */
#include "ports.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/gui/iplugview.h"
#include "base/source/fobject.h"
#include <X11/Xlib.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <array>
#include <chrono>
#include <thread>

using namespace Steinberg;
using namespace Steinberg::Vst;
class Host final: public FObject, public IPlugFrame, public Linux::IRunLoop, public IComponentHandler {
public:
 Linux::ITimerHandler* timer=nullptr;
 int32 restartFlags=0;
 int edits=0;
 tresult PLUGIN_API resizeView(IPlugView* view,ViewRect* r)override{return view->onSize(r);}
 tresult PLUGIN_API registerEventHandler(Linux::IEventHandler*,Linux::FileDescriptor)override{return kNotImplemented;}
 tresult PLUGIN_API unregisterEventHandler(Linux::IEventHandler*)override{return kNotImplemented;}
 tresult PLUGIN_API registerTimer(Linux::ITimerHandler* h,Linux::TimerInterval)override{
  if(timer)return kResultFalse;timer=h;h->addRef();return kResultOk;
 }
 tresult PLUGIN_API unregisterTimer(Linux::ITimerHandler* h)override{
  if(timer!=h)return kResultFalse;timer=nullptr;h->release();return kResultOk;
 }
 tresult PLUGIN_API beginEdit(ParamID)override{return kResultOk;}
 tresult PLUGIN_API performEdit(ParamID,ParamValue)override{++edits;return kResultOk;}
 tresult PLUGIN_API endEdit(ParamID)override{return kResultOk;}
 tresult PLUGIN_API restartComponent(int32 flags)override{restartFlags|=flags;return kResultOk;}
 void pump(Display* display){
  XSync(display,False);
  for(int i=0;i<5;++i){
   std::this_thread::sleep_for(std::chrono::milliseconds(20));
   if(timer)timer->onTimer();
  }
 }
 OBJ_METHODS(Host,FObject)
 DEFINE_INTERFACES
  DEF_INTERFACE(IPlugFrame)
  DEF_INTERFACE(Linux::IRunLoop)
  DEF_INTERFACE(IComponentHandler)
 END_DEFINE_INTERFACES(FObject)
 REFCOUNT_METHODS(FObject)
};
static void click(Display* display,Window child,Host& host,int x,int y){
 XEvent ev{};ev.xbutton.display=display;ev.xbutton.window=child;ev.xbutton.root=DefaultRootWindow(display);
 ev.xbutton.x=x;ev.xbutton.y=y;ev.xbutton.button=1;ev.xbutton.same_screen=True;
 ev.xbutton.type=ButtonPress;assert(XSendEvent(display,child,False,ButtonPressMask,&ev));
 ev.xbutton.type=ButtonRelease;assert(XSendEvent(display,child,False,ButtonReleaseMask,&ev));
 host.pump(display);
}
int main(int argc,char** argv){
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
 assert(controller->setParamNormalized(P_FFT_SIZE,.8)==kResultOk);
 assert(component->setActive(true)==kResultOk);assert(audio->setProcessing(true)==kResultOk);
 auto view=owned(controller->createView(ViewType::kEditor));assert(view);
 assert(view->setFrame(host.get())==kResultTrue);
 ViewRect rect{};assert(view->getSize(&rect)==kResultOk&&rect.getWidth()==1024&&rect.getHeight()==670);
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
 assert(controller->getParamNormalized(P_FFT_SIZE)<.01&&audio->getLatencySamples()==256);
 assert((host->restartFlags&kLatencyChanged)&&host->edits>0);
 l.fill(0);r.fill(0);ib.silenceFlags=0;assert(audio->process(data)==kResultOk);
 host->pump(display);
 assert(view->removed()==kResultOk);assert(!host->timer);
 view->setFrame(nullptr);view=nullptr;
 XDestroyWindow(display,parent);XCloseDisplay(display);
 assert(audio->setProcessing(false)==kResultOk);assert(component->setActive(false)==kResultOk);
 controller->setComponentHandler(nullptr);assert(component->terminate()==kResultOk);
 std::puts("VST3 bundle smoke: all six latency/impulse checks, embedded X11 editor and latency notification passed");
 return 0;
}
