/* SPDX-License-Identifier: GPL-3.0-or-later
 * Cross-platform VST3 adapter. The editor layout and DSP are the same C
 * implementation used by LV2. A non-distributable single component keeps the native
 * editor's atomic telemetry local to its own processing instance.
 */
#include "abi.h"
#include "ports.h"
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "public.sdk/source/common/pluginview.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/base/ibstream.h"
#include "base/source/fstreamer.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>

#ifndef LAINO_VERSION
#define LAINO_VERSION "0.3.0"
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
namespace {
const FUID lainoUID(0xDB847762,0x32B24FA2,0xAD7CB0EF,0xBB84D129);
constexpr ParamID bypassID=PORT_COUNT;
constexpr size_t slots=PORT_COUNT+1;
constexpr int32 stateVersion=1;
constexpr size_t profileCapacity=40+8*(8192/2+1);
using Values=std::array<float,slots>;
bool isParam(ParamID id){return (id>=P_LEARN&&id<P_LATENCY)||id==P_FFT_SIZE||id==bypassID;}
bool toggle(ParamID id){return id==P_LEARN||id==P_CLEAR||id==P_DELTA||id==bypassID;}
bool discrete(ParamID id){return toggle(id)||id==P_DYN_MODE||id==P_FFT_SIZE;}
double clampN(double n){return std::isfinite(n)?std::clamp(n,0.,1.):0.;}
unsigned fftChoice(double n){return static_cast<unsigned>(std::lround(5*clampN(n)));}
unsigned fftValue(double n){return 256u<<fftChoice(n);}
unsigned fftSlot(double value){
 if(!std::isfinite(value))return 4;
 unsigned i=0;
 while(i<5&&value>=1.5*(256u<<i))++i;
 return i;
}
double plain(ParamID id,double n){
 n=clampN(n);
 if(id==P_FFT_SIZE)return fftValue(n);
 if(id==P_DYN_MODE)return std::round(n*2);
 if(toggle(id))return n>=.5?1:0;
 if(id>=PORT_COUNT)return 0;
 auto s=specs[id];return s.lo+(s.hi-s.lo)*n;
}
double normal(ParamID id,double v){
 if(id==P_FFT_SIZE)return fftSlot(v)/5.;
 if(toggle(id))return v>=.5?1:0;
 if(id==P_DYN_MODE)return std::clamp(std::round(v),0.,2.)/2;
 if(id>=PORT_COUNT)return 0;
 auto s=specs[id];if(!std::isfinite(v))v=s.def;
 return clampN((v-s.lo)/(s.hi-s.lo));
}
double initial(ParamID id){return id==bypassID?0:normal(id,specs[id].def);}
int steps(ParamID id){return id==P_FFT_SIZE?5:id==P_DYN_MODE?2:toggle(id)?1:0;}
void titleFor(ParamID id,char* name,size_t cap,const char*& unit){
 unit="";
 switch(id){
  case P_LEARN:std::snprintf(name,cap,"Capture noise");break;
  case P_CLEAR:std::snprintf(name,cap,"Clear noise print");break;
  case P_DEPTH:std::snprintf(name,cap,"Reduction");unit="dB";break;
  case P_BIAS:std::snprintf(name,cap,"Sensitivity");unit="dB";break;
  case P_RESPONSE:std::snprintf(name,cap,"Response");unit="ms";break;
  case P_DYN_MODE:std::snprintf(name,cap,"Spectral dynamics");break;
  case P_THRESHOLD:std::snprintf(name,cap,"Threshold / bin");unit="dB";break;
  case P_RATIO:std::snprintf(name,cap,"Ratio");break;
  case P_RANGE:std::snprintf(name,cap,"Range");unit="dB";break;
  case P_CROSS:std::snprintf(name,cap,"Cross texture");unit="%";break;
  case P_MIX:std::snprintf(name,cap,"Mix");unit="%";break;
  case P_DELTA:std::snprintf(name,cap,"Difference");break;
  case P_GAIN:std::snprintf(name,cap,"Output");unit="dB";break;
  case P_FFT_SIZE:std::snprintf(name,cap,"FFT size");unit="samples";break;
  case bypassID:std::snprintf(name,cap,"Bypass");break;
  default:std::snprintf(name,cap,"Shape %.0f Hz",31.25*std::pow(2.,(id-P_EQ0)*.5));unit="dB";break;
 }
}
ParameterInfo paramInfo(ParamID id){
 ParameterInfo info{};char name[80];const char* unit;titleFor(id,name,sizeof name,unit);
 UString(info.title,128).fromAscii(name);UString(info.shortTitle,128).fromAscii(name);
 UString(info.units,128).fromAscii(unit);
 info.id=id;info.stepCount=steps(id);info.defaultNormalizedValue=initial(id);info.unitId=kRootUnitId;
 // Capture, Clear and FFT are explicit operations, never automation targets.
 info.flags=(id==P_LEARN||id==P_CLEAR||id==P_FFT_SIZE)?0:ParameterInfo::kCanAutomate;
 if(id==P_DYN_MODE||id==P_FFT_SIZE)info.flags|=ParameterInfo::kIsList;
 if(id==bypassID)info.flags|=ParameterInfo::kIsBypass;
 return info;
}
class PortParameter final:public RangeParameter{
 ParamID id_;
public:
 explicit PortParameter(ParamID id):RangeParameter(paramInfo(id),id==bypassID?0:specs[id].lo,id==bypassID?1:specs[id].hi),id_(id){
  setPrecision(discrete(id)?0:1);info.defaultNormalizedValue=valueNormalized=initial(id);
 }
 ParamValue toPlain(ParamValue n)const override{return plain(id_,n);}
 ParamValue toNormalized(ParamValue v)const override{return normal(id_,v);}
 void toString(ParamValue n,String128 string)const override{
  if(id_==P_DYN_MODE){
   static const char* names[]={"Off","Gate","Compress"};UString(string,128).fromAscii(names[static_cast<int>(plain(id_,n))]);
  }else if(id_==P_FFT_SIZE){
   char b[16];std::snprintf(b,sizeof b,"%u",fftValue(n));UString(string,128).fromAscii(b);
  }else if(toggle(id_))UString(string,128).fromAscii(n>=.5?"On":"Off");
  else RangeParameter::toString(n,string);
 }
};
struct Profile {
 std::array<char,profileCapacity> bytes{};
 size_t size=0;
};
uint32_t mapURI(void*,const char* uri){return !std::strcmp(uri,PLUGIN_URI "#noise-print")?1u:!std::strcmp(uri,LV "ext/atom#String")?2u:0u;}
int storePrint(void* h,uint32_t key,const void* bytes,size_t size,uint32_t type,uint32_t){
 auto& f=*static_cast<Profile*>(h);
 if(key!=1||type!=2||size>f.bytes.size()||!bytes)return 2;
 std::memcpy(f.bytes.data(),bytes,size);f.size=size;return 0;
}
const void* fetchPrint(void* h,uint32_t key,size_t* n,uint32_t* type,uint32_t* flags){
 auto& f=*static_cast<Profile*>(h);
 if(key!=1||!f.size)return nullptr;
 *n=f.size;*type=2;*flags=3;return f.bytes.data();
}

// Non-real-time state writer to audio-thread-owned DSP. Fixed atomic storage
// and seqlock mean no allocation, lock or dangling buffer in process().
class PendingPrint {
 std::array<std::atomic<unsigned char>,profileCapacity> bytes_{};
 std::atomic<size_t> size_{0};
 std::atomic<uint32_t> serial_{0};
public:
 uint32_t write(const Profile& f){
  serial_.fetch_add(1);size_.store(f.size);
  for(size_t i=0;i<f.size;++i)bytes_[i].store(static_cast<unsigned char>(f.bytes[i]),std::memory_order_relaxed);
  return serial_.fetch_add(1)+1;
 }
 uint32_t serial()const{return serial_.load();}
 bool read(Profile& f,uint32_t& serial)const{
  auto a=serial_.load();if(a&1)return false;
  auto size=size_.load();if(size>profileCapacity)return false;
  for(size_t i=0;i<size;++i)f.bytes[i]=static_cast<char>(bytes_[i].load(std::memory_order_relaxed));
  if(a!=serial_.load())return false;
  f.size=size;serial=a;return true;
 }
};

class Editor;
class Effect final:public SingleComponentEffect{
 const Descriptor* desc_=lv2_descriptor(0);
 const StateInterface* state_=nullptr;
 Handle dsp_=nullptr;
 std::array<std::atomic<float>,slots> normalized_{};
 std::array<float,PORT_COUNT> controls_{};
 PendingPrint pending_;
 std::atomic<uint32_t> applied_{0};
 uint32_t notifiedLatency_=4096;
 std::atomic<bool> dirty_{false};
 void freeDSP(){if(dsp_){desc_->cleanup(dsp_);dsp_=nullptr;}}
 void setControls(const Values& v){
  for(ParamID id=P_LEARN;id<PORT_COUNT;++id)if(id!=P_LATENCY)controls_[id]=static_cast<float>(plain(id,v[id]));
  // Host bypass is transparent with the same latency, including when Difference
  // or output trim is active. The native engine continues to track its history.
  if(v[bypassID]>=.5f){controls_[P_MIX]=0;controls_[P_GAIN]=0;controls_[P_DELTA]=0;}
 }
 Values values()const{
  Values v{};for(ParamID id=0;id<slots;++id)if(isParam(id))v[id]=normalized_[id].load();
  return v;
 }
 void applyPending(){
  auto a=pending_.serial();
  if(!a||a==applied_.load()||(a&1)||!dsp_)return;
  Profile f;uint32_t actual=0;
  if(pending_.read(f,actual)&&actual!=applied_.load()){
   if(state_->restore(dsp_,fetchPrint,&f,0,nullptr)==0)applied_.store(actual);
  }
 }
 bool snapshot(Profile& out){
  for(int tries=0;tries<128;++tries){
   uint32_t a=pending_.serial(),applied=applied_.load();
   if(a&1)continue;
   if(a!=applied){
    uint32_t serial=0;
    if(pending_.read(out,serial)&&serial==a)return true;
   }else if(dsp_&&state_->save(dsp_,storePrint,&out,0,nullptr)==0&&a==pending_.serial())return true;
  }
  return false;
 }
public:
 Effect(){for(ParamID id=0;id<slots;++id)normalized_[id].store(isParam(id)?static_cast<float>(initial(id)):0);}
 ~Effect() override{freeDSP();}
 static FUnknown* createInstance(void*){return static_cast<IComponent*>(new Effect);}
 Handle dsp()const{return dsp_;}
 tresult PLUGIN_API initialize(FUnknown* context) override{
  if(SingleComponentEffect::initialize(context)!=kResultOk)return kResultFalse;
  addAudioInput(STR16("Stereo input"),SpeakerArr::kStereo);
  addAudioOutput(STR16("Stereo output"),SpeakerArr::kStereo);
  for(ParamID id=P_LEARN;id<slots;++id)if(isParam(id))parameters.addParameter(new PortParameter(id));
  URIDMap map{nullptr,mapURI};Feature f{LV "ext/urid#map",&map};const Feature* features[]={&f,nullptr};
  state_=static_cast<const StateInterface*>(desc_->extension_data(LV "ext/state#interface"));
  dsp_=desc_->instantiate(desc_,48000,nullptr,features);
  if(!dsp_||!state_){freeDSP();return kOutOfMemory;}
  for(ParamID id=P_LEARN;id<PORT_COUNT;++id)desc_->connect_port(dsp_,id,&controls_[id]);
  setControls(values());desc_->activate(dsp_);desc_->run(dsp_,0);
  return kResultOk;
 }
 tresult PLUGIN_API terminate() override{
  freeDSP();return SingleComponentEffect::terminate();
 }
 tresult PLUGIN_API setBusArrangements(SpeakerArrangement* in,int32 ni,SpeakerArrangement* out,int32 no) override{
  if(ni!=1||no!=1||!in||!out||in[0]!=SpeakerArr::kStereo||out[0]!=SpeakerArr::kStereo)return kResultFalse;
  return SingleComponentEffect::setBusArrangements(in,ni,out,no);
 }
 tresult PLUGIN_API setupProcessing(ProcessSetup& s) override{
  auto r=SingleComponentEffect::setupProcessing(s);if(r!=kResultOk)return r;
  if(!dsp_)return kResultFalse;
  setControls(values());applyPending();
  return laino_set_rate(dsp_,s.sampleRate)?kResultOk:kResultFalse;
 }
 tresult PLUGIN_API setActive(TBool active) override{
  if(!dsp_)return kResultFalse;
  if(active){setControls(values());applyPending();desc_->activate(dsp_);desc_->run(dsp_,0);}
  else desc_->deactivate(dsp_);
  return SingleComponentEffect::setActive(active);
 }
 tresult PLUGIN_API setProcessing(TBool) override{return kResultOk;}
 tresult PLUGIN_API canProcessSampleSize(int32 size) override{return size==kSample32?kResultTrue:kResultFalse;}
 uint32 PLUGIN_API getLatencySamples() override{return fftValue(normalized_[P_FFT_SIZE].load());}
 uint32 PLUGIN_API getTailSamples() override{return 2*getLatencySamples();}
 ParamValue PLUGIN_API getParamNormalized(ParamID id) override{
  return isParam(id)?normalized_[id].load():0;
 }
 void notifyLatency(){
  uint32_t n=getLatencySamples();
  if(n!=notifiedLatency_){
   notifiedLatency_=n;
   if(auto* h=getComponentHandler())h->restartComponent(kLatencyChanged);
  }
  if(dirty_.exchange(false))setDirty(true);
 }
 tresult PLUGIN_API setParamNormalized(ParamID id,ParamValue value) override{
  if(!isParam(id))return kInvalidArgument;
  auto v=discrete(id)?normal(id,plain(id,value)):clampN(value);
  normalized_[id].store(static_cast<float>(v));
  tresult r=SingleComponentEffect::setParamNormalized(id,v);
  // This is the controller/main-thread path. Never call restartComponent from process().
  if(id==P_FFT_SIZE)notifyLatency();
  if(id==P_LEARN||id==P_CLEAR)setDirty(true);
  return r;
 }
 tresult PLUGIN_API getState(IBStream* stream) override{
  if(!stream)return kInvalidArgument;
  Profile f;if(!snapshot(f))return kResultFalse;
  IBStreamer s(stream,kLittleEndian);
  if(!s.writeInt32(stateVersion))return kResultFalse;
  auto v=values();
  for(ParamID id=P_LEARN;id<slots;++id)if(isParam(id)){
   // Transient capture and clear toggles must never trigger on session restore.
   if(!s.writeDouble(id==P_LEARN||id==P_CLEAR?0.:v[id]))return kResultFalse;
  }
  if(!s.writeInt32(static_cast<int32>(f.size)))return kResultFalse;
  int32 written=0;
  if(f.size&&(stream->write(f.bytes.data(),static_cast<int32>(f.size),&written)!=kResultOk||written!=static_cast<int32>(f.size)))return kResultFalse;
  return kResultOk;
 }
 tresult PLUGIN_API setState(IBStream* stream) override{
  if(!stream)return kInvalidArgument;
  IBStreamer s(stream,kLittleEndian);int32 version=0;
  if(!s.readInt32(version)||version!=stateVersion)return kResultFalse;
  Values next{};
  for(ParamID id=P_LEARN;id<slots;++id)if(isParam(id)){
   double v=0;if(!s.readDouble(v)||!std::isfinite(v))return kResultFalse;
   next[id]=static_cast<float>(id==P_LEARN||id==P_CLEAR?0:discrete(id)?normal(id,plain(id,v)):clampN(v));
  }
  Profile f;int32 n=0,read=0;
  if(!s.readInt32(n)||n<0||static_cast<size_t>(n)>f.bytes.size())return kResultFalse;
  f.size=static_cast<size_t>(n);
  if(n&&(stream->read(f.bytes.data(),n,&read)!=kResultOk||read!=n||!laino_validate_profile(f.bytes.data(),f.size)))return kResultFalse;
  // Publish only after validating the entire state; actual DSP mutation is on
  // its owning thread (or while processing is inactive in setup/activate).
  for(ParamID id=P_LEARN;id<slots;++id)if(isParam(id)){
   normalized_[id].store(next[id]);SingleComponentEffect::setParamNormalized(id,next[id]);
  }
  pending_.write(f);
  notifyLatency();return kResultOk;
 }
 tresult PLUGIN_API setComponentState(IBStream* stream) override{return setState(stream);}
 IPlugView* PLUGIN_API createView(FIDString name) override;
 tresult PLUGIN_API process(ProcessData& data) override{
  if(!dsp_)return kResultFalse;
  applyPending();
  auto v=values();
  // Evaluate the last point <= each small processing segment. Interpolate
  // continuous parameters; step manual/list parameters. No runtime allocation.
  struct Curve{
   IParamValueQueue* q=nullptr;int32 index=0,prevOffset=-1,nextOffset=0;
   double prev=0,next=0;bool pending=false;
   void advance(){pending=false;if(!q)return;while(index<q->getPointCount())
     if(q->getPoint(index++,nextOffset,next)==kResultTrue){next=clampN(next);pending=true;return;}}
   double at(int32 offset,bool step){
    while(pending&&nextOffset<=offset){prev=next;prevOffset=nextOffset;advance();}
    if(step||!pending||nextOffset<=prevOffset)return prev;
    return prev+(next-prev)*std::clamp(double(offset-prevOffset)/double(nextOffset-prevOffset),0.,1.);
   }
  };
  std::array<Curve,slots> curves{};
  for(ParamID id=P_LEARN;id<slots;++id)if(isParam(id))curves[id].prev=v[id];
  if(auto* changes=data.inputParameterChanges)for(int32 i=0;i<changes->getParameterCount();++i){
   auto* q=changes->getParameterData(i);
   if(q&&isParam(q->getParameterId())){auto& c=curves[q->getParameterId()];c.q=q;c.advance();}
  }
  auto eval=[&](int32 offset){
   for(ParamID id=P_LEARN;id<slots;++id)if(isParam(id)&&curves[id].q){
    v[id]=static_cast<float>(curves[id].at(offset,discrete(id)));
   }
   setControls(v);
  };
  auto finish=[&](){
   for(ParamID id=P_LEARN;id<slots;++id)if(isParam(id)&&curves[id].q){
    const float prior=normalized_[id].exchange(v[id]);
    if((id==P_LEARN||id==P_CLEAR)&&prior!=v[id])dirty_.store(true);
   }
  };
  if(data.numSamples<=0||data.numInputs==0||data.numOutputs==0){
   eval(data.numSamples>0?data.numSamples-1:0);desc_->run(dsp_,0);finish();return kResultOk;
  }
  if(data.symbolicSampleSize!=kSample32||!data.inputs||!data.outputs||
     data.inputs[0].numChannels!=2||data.outputs[0].numChannels!=2)return kResultFalse;
  auto& ib=data.inputs[0];auto& ob=data.outputs[0];
  const float* in[2]={nullptr,nullptr};float* out[2]={nullptr,nullptr};
  for(int c=0;c<2;++c){
   if(ib.channelBuffers32&&!(ib.silenceFlags&(uint64(1)<<c)))in[c]=ib.channelBuffers32[c];
   if(ob.channelBuffers32)out[c]=ob.channelBuffers32[c];
  }
  std::array<float,64> zero{},sinkL{},sinkR{};
  for(int32 pos=0;pos<data.numSamples;){
   int32 count=std::min<int32>(data.numSamples-pos,64);
   eval(pos+count-1);
   desc_->connect_port(dsp_,P_IN_L,const_cast<float*>(in[0]?in[0]+pos:zero.data()));
   desc_->connect_port(dsp_,P_IN_R,const_cast<float*>(in[1]?in[1]+pos:zero.data()));
   desc_->connect_port(dsp_,P_OUT_L,out[0]?out[0]+pos:sinkL.data());
   desc_->connect_port(dsp_,P_OUT_R,out[1]?out[1]+pos:sinkR.data());
   desc_->run(dsp_,static_cast<uint32>(count));pos+=count;
  }
  finish();ob.silenceFlags=0;
  for(int c=0;c<2;++c){
   bool silent=true;
   if(out[c])for(int32 i=0;i<data.numSamples;++i)if(out[c][i]!=0.f){silent=false;break;}
   if(silent)ob.silenceFlags|=(uint64(1)<<c);
  }
  return kResultOk;
 }
};

class Editor final:public CPluginView
#if defined(__linux__)
 ,public Linux::ITimerHandler
#endif
{
 Effect* effect_;
 Handle ui_=nullptr;
 const UIDescriptor* desc_=lv2ui_descriptor(0);
 const IdleInterface* idle_=nullptr;
#if defined(__linux__)
 Linux::IRunLoop* loop_=nullptr;
#else
 static void poll(void* context){static_cast<Editor*>(context)->tick();}
#endif
 std::array<bool,slots> grabbed_{};
 std::array<float,slots> last_{};
 static void write(Handle h,uint32_t port,uint32_t size,uint32_t format,const void* data){
  auto& e=*static_cast<Editor*>(h);
  if(!isParam(port)||size!=sizeof(float)||format||!data)return;
  float v;std::memcpy(&v,data,sizeof v);auto n=normal(port,v);
  if(!e.grabbed_[port])e.effect_->beginEdit(port);
  e.effect_->setParamNormalized(port,n);e.effect_->performEdit(port,n);
  if(!e.grabbed_[port])e.effect_->endEdit(port);
 }
 static void touch(Handle h,uint32_t port,bool down){
  auto& e=*static_cast<Editor*>(h);
  if(!isParam(port)||down==e.grabbed_[port])return;
  e.grabbed_[port]=down;
  if(down)e.effect_->beginEdit(port);else e.effect_->endEdit(port);
 }
 static int resize(Handle h,int w,int ht){
  auto& e=*static_cast<Editor*>(h);
  if(w!=1024||ht!=670)return 1;
  ViewRect r(0,0,w,ht);
  // The host obtained this fixed size through getSize() already.
  return e.plugFrame&&e.plugFrame->resizeView(&e,&r)==kResultOk?0:1;
 }
 UITouch touch_{this,touch};
 UIResize resize_{this,resize};
 void sync(){
  if(!ui_)return;
  for(ParamID id=P_LEARN;id<PORT_COUNT;++id)if(isParam(id)){
   float n=static_cast<float>(effect_->getParamNormalized(id));
   if(last_[id]!=n){
    float v=static_cast<float>(plain(id,n));
    desc_->port_event(ui_,id,sizeof v,0,&v);last_[id]=n;
   }
  }
  effect_->notifyLatency();
 }
 void tick(){if(ui_){sync();idle_->idle(ui_);}}
public:
 explicit Editor(Effect* effect):effect_(effect){
  effect_->addRef();setRect(ViewRect(0,0,1024,670));last_.fill(-1);
 }
 ~Editor() override{if(ui_)removed();effect_->release();}
 tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override{
#if defined(_WIN32)
  return type&&!std::strcmp(type,kPlatformTypeHWND)?kResultTrue:kResultFalse;
#elif defined(__APPLE__)
  return type&&!std::strcmp(type,kPlatformTypeNSView)?kResultTrue:kResultFalse;
#else
  return type&&!std::strcmp(type,kPlatformTypeX11EmbedWindowID)?kResultTrue:kResultFalse;
#endif
 }
 tresult PLUGIN_API attached(void* parent,FIDString type) override{
  if(ui_||!parent||!effect_->dsp()||isPlatformTypeSupported(type)!=kResultTrue)return kResultFalse;
 #if defined(__linux__)
  if(plugFrame)plugFrame->queryInterface(Linux::IRunLoop::iid,reinterpret_cast<void**>(&loop_));
  if(!loop_&&effect_->getHostContext())effect_->getHostContext()->queryInterface(Linux::IRunLoop::iid,reinterpret_cast<void**>(&loop_));
  if(!loop_)return kResultFalse;
  if(CPluginView::attached(parent,type)!=kResultOk){loop_->release();loop_=nullptr;return kResultFalse;}
#else
  if(CPluginView::attached(parent,type)!=kResultOk)return kResultFalse;
#endif
  Feature fp{LV "extensions/ui#parent",parent},fi{LV "ext/instance-access",effect_->dsp()};
  Feature ft{LV "extensions/ui#touch",&touch_},fr{LV "extensions/ui#resize",&resize_},fd{LV "extensions/ui#idleInterface",nullptr};
  const Feature* features[]={&fp,&fi,&ft,&fr,&fd,nullptr};Handle widget=nullptr;
  ui_=desc_->instantiate(desc_,PLUGIN_URI,nullptr,write,this,&widget,features);
  idle_=static_cast<const IdleInterface*>(desc_->extension_data(LV "extensions/ui#idleInterface"));
  if(!ui_||!idle_
#if defined(__linux__)
     ||loop_->registerTimer(this,30)!=kResultOk
#endif
    ){
   if(ui_){desc_->cleanup(ui_);ui_=nullptr;}
#if defined(__linux__)
   loop_->release();loop_=nullptr;
#endif
   CPluginView::removed();return kResultFalse;
  }
#if !defined(__linux__)
  laino_ui_set_poll(ui_,poll,this);
#endif
  last_.fill(-1);tick();return kResultOk;
 }
 tresult PLUGIN_API removed() override{
#if defined(__linux__)
  if(loop_){loop_->unregisterTimer(this);loop_->release();loop_=nullptr;}
#else
  if(ui_)laino_ui_set_poll(ui_,nullptr,nullptr);
#endif
  if(ui_){desc_->cleanup(ui_);ui_=nullptr;}
  for(ParamID id=0;id<slots;++id)if(grabbed_[id]){effect_->endEdit(id);grabbed_[id]=false;}
  return CPluginView::removed();
 }
#if defined(__linux__)
 void PLUGIN_API onTimer() override{tick();}
#endif
 tresult PLUGIN_API canResize() override{return kResultFalse;}
 tresult PLUGIN_API checkSizeConstraint(ViewRect* r) override{
  if(!r)return kInvalidArgument;r->right=r->left+1024;r->bottom=r->top+670;return kResultTrue;
 }
 OBJ_METHODS(Editor,CPluginView)
 DEFINE_INTERFACES
#if defined(__linux__)
  DEF_INTERFACE(Linux::ITimerHandler)
#endif
 END_DEFINE_INTERFACES(CPluginView)
 REFCOUNT_METHODS(CPluginView)
};
IPlugView* Effect::createView(FIDString name){
 return name&&!std::strcmp(name,ViewType::kEditor)?new Editor(this):nullptr;
}
} // namespace

BEGIN_FACTORY_DEF("ixi audio","https://www.ixi-audio.net/","")
 DEF_CLASS2(INLINE_UID_FROM_FUID(lainoUID),PClassInfo::kManyInstances,
   kVstAudioEffectClass,"Laino",0,"Fx|Restoration",LAINO_VERSION,kVstVersionString,Effect::createInstance)
END_FACTORY
