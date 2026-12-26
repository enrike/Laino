/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "processor.h"
#include <stdlib.h>
#include <stdio.h>
#include <inttypes.h>
#include <float.h>

static void fft(Processor *p,Complex *x,int inverse) {
    for(unsigned i=0;i<FFT_N;++i) {
        unsigned j=p->bitrev[i];
        if(j>i){Complex t=x[i];x[i]=x[j];x[j]=t;}
    }
    for(unsigned step=2;step<=FFT_N;step*=2) {
        unsigned half=step/2, stride=FFT_N/step;
        for(unsigned base=0;base<FFT_N;base+=step)
            for(unsigned j=0;j<half;++j) {
                Complex w=p->twiddle[j*stride];
                if(inverse)w=conjf(w);
                Complex a=x[base+j],b=w*x[base+j+half];
                x[base+j]=a+b;x[base+j+half]=a-b;
            }
    }
}

static void publish_profile(Processor *p,int valid) {
    atomic_fetch_add(&p->view.seq,1);
    for(unsigned k=0;k<BINS;++k) atomic_store(&p->view.profile[k],valid?p->noise[k]:0);
    atomic_store(&p->view.valid,valid);
    atomic_fetch_add(&p->view.seq,1);
    p->use_profile=valid;
}
static void begin_capture(Processor *p) {
    p->nlearn=0;p->warmup=FFT_N/HOP;
    memset(p->learned,0,sizeof p->learned);
    p->learning=1;
    atomic_store(&p->view.result,0);
    atomic_store(&p->view.frames,0);
    atomic_store(&p->view.capturing,1);
}
static void finish_capture(Processor *p) {
    float maxp=0;
    for(unsigned k=0;k<BINS;++k) maxp=fmaxf(maxp,p->learned[k]);
    if(p->nlearn>=8 && maxp>1e-12f) {
        /* Average power, not peak-hold: less bias from isolated noise spikes. */
        memcpy(p->noise,p->learned,sizeof p->noise);
        publish_profile(p,1);
        atomic_store(&p->view.result,1);
    } else {
        /* A short or silent capture must not overwrite an existing print. */
        atomic_store(&p->view.result,-1);
    }
    p->learning=0;
    atomic_store(&p->view.capturing,0);
}
static void clear_profile(Processor *p) {
    memset(p->noise,0,sizeof p->noise);
    publish_profile(p,0);
    atomic_store(&p->view.result,0);
    if(p->learning)begin_capture(p);
}

static float read_control(Processor *p,unsigned k) {
    return p->ports[k]?safe_control(k,*p->ports[k]):specs[k].def;
}
static void controls(Processor *p) {
    for(unsigned k=P_LEARN;k<P_LATENCY;++k) p->control[k]=read_control(p,k);
    int learn=p->control[P_LEARN]>=.5f,clear=p->control[P_CLEAR]>=.5f;
    if(learn&&!p->learning)begin_capture(p);
    if(!learn&&p->learning)finish_capture(p);
    if(clear&&!p->clear_held){clear_profile(p);atomic_fetch_add(&p->view.clear_ack,1);}
    p->clear_held=clear;
}

static void frame(Processor *p) {
    const float dt=HOP/p->rate;
    const float fall=1-expf(-dt/(p->control[P_RESPONSE]*.001f));
    const float rise=1-expf(-dt/.012f);
    const float eqa=1-expf(-dt/.025f);
    float depth=p->control[P_DEPTH],floor=amplitude(-depth),floor2=floor*floor;
    float bias=amplitude(p->control[P_BIAS]);bias*=bias;
    float mode=roundf(p->control[P_DYN_MODE]),range=p->control[P_RANGE];
    float threshold=p->control[P_THRESHOLD],ratio=p->control[P_RATIO];
    float cross=p->control[P_CROSS]*.01f;
    float in[BANDS]={0},out[BANDS]={0},noise[BANDS]={0},atten[BANDS];
    for(unsigned b=0;b<BANDS;++b) {
        p->eq_smooth[b]+=(amplitude(p->control[P_EQ0+b])-p->eq_smooth[b])*eqa;
        atten[b]=1;
    }
    for(unsigned c=0;c<2;++c) {
        for(unsigned i=0;i<FFT_N;++i) p->x[c][i]=p->window[i]*p->input[c][(p->pos+i)&(FFT_N-1)];
        fft(p,p->x[c],0);
    }
    int collect=p->learning&&p->warmup==0;
    if(p->learning&&p->warmup)p->warmup--;
    if(collect&&p->nlearn<1000000000U)p->nlearn++;
    /* Stereo-linked estimates: both channels get the same mask. */
    for(unsigned k=0;k<BINS;++k) {
        float power=fmaxf(magnitude2(p->x[0][k]),magnitude2(p->x[1][k]))*p->norm2[k];
        unsigned b=p->band[k];
        in[b]=fmaxf(in[b],power);
        noise[b]=fmaxf(noise[b],p->noise[k]);
        if(collect)p->learned[k]+=(power-p->learned[k])/p->nlearn;
        /* Short, asymmetric power envelope retains transients, but reduces
           dependence on single stochastic FFT frames. */
        float old=p->power_env[k];
        p->power_env[k]=old+(power-old)*(power>old?.72f:.23f);
        float g=1;
        if(!p->learning&&p->use_profile&&depth>0) {
            /* Bounded power-domain spectral subtraction. */
            float est=p->noise[k]*bias;
            if(est>1e-17f)g=sqrtf(limit(1-est/fmaxf(p->power_env[k],1e-17f),floor2,1));
        }
        p->wanted[k]=g;
    }
    if(collect)atomic_store(&p->view.frames,(int)p->nlearn);
    for(unsigned k=0;k<BINS;++k) {
        unsigned lo=k?k-1:k,hi=k+1<BINS?k+1:k;
        /* Narrow three-bin mask regularization, only in the attenuation path. */
        float want=.16f*p->wanted[lo]+.68f*p->wanted[k]+.16f*p->wanted[hi];
        want=limit(want,floor,1);
        float g=p->noise_gain[k];
        g+=(want-g)*(want>g?rise:fall);
        if(!p->use_profile||depth==0||p->learning)g=1;
        p->noise_gain[k]=g;
        float lev=power_db(p->power_env[k]*g*g),dynDB=0;
        if(!p->learning) {
            if(mode==1)dynDB=-fminf(range,fmaxf(0,(threshold-lev)*ratio));
            if(mode==2)dynDB=-fminf(range,fmaxf(0,(lev-threshold)*(1-1/ratio)));
        }
        float d=amplitude(dynDB),dg=p->dyn_gain[k];
        dg+=(d-dg)*(d<dg?rise:fall);
        if(mode==0||p->learning)dg=1;
        p->dyn_gain[k]=dg;
        unsigned b0=p->band0[k],b1=b0+1<BANDS?b0+1:b0;
        float eq=p->eq_smooth[b0]+p->frac[k]*(p->eq_smooth[b1]-p->eq_smooth[b0]);
        float mask=p->learning?1:g*dg*eq;
        Complex l=p->x[0][k]*mask,r=p->x[1][k]*mask;
        if(cross>0&&!p->learning) {
            /* Creative stereo crossing: sum phases, harmonic-mean magnitude.
               The magnitude is bounded by the two input magnitudes; this
               avoids the unbounded level dependence of raw multiplication. */
            float lm=sqrtf(magnitude2(l)),rm=sqrtf(magnitude2(r));
            Complex texture=(lm+rm>1e-20f)?(l*r)*(2/(lm+rm)):0;
            l+=(texture-l)*cross;r+=(texture-r)*cross;
        }
        if(k==0||k==FFT_N/2){l=crealf(l);r=crealf(r);}
        p->x[0][k]=l;p->x[1][k]=r;
        if(k!=0&&k!=FFT_N/2){p->x[0][FFT_N-k]=conjf(l);p->x[1][FFT_N-k]=conjf(r);}
        unsigned b=p->band[k];
        out[b]=fmaxf(out[b],fmaxf(magnitude2(l),magnitude2(r))*p->norm2[k]);
        atten[b]=fminf(atten[b],g*dg);
    }
    for(unsigned c=0;c<2;++c) {
        fft(p,p->x[c],1);
        for(unsigned i=0;i<FFT_N;++i)
            p->ola[c][(p->pos+i)&(FFT_N-1)]+=crealf(p->x[c][i])*p->window[i]/(2*FFT_N);
    }
    const float decay=dt*24;
    for(unsigned b=0;b<BANDS;++b) {
        float x=fmaxf(power_db(in[b]),atomic_load(&p->view.meter_in[b])-decay);
        float y=fmaxf(power_db(out[b]),atomic_load(&p->view.meter_out[b])-decay);
        atomic_store(&p->view.meter_in[b],x);
        atomic_store(&p->view.meter_out[b],y);
        atomic_store(&p->view.meter_noise[b],power_db(noise[b]));
        atomic_store(&p->view.meter_gain[b],20*log10f(fmaxf(atten[b],1e-8f)));
    }
}

static Handle instantiate(const Descriptor *d,double rate,const char *path,Features features) {
    (void)d;(void)path;
    if(!isfinite(rate)||rate<8000||rate>384000)return NULL;
    Processor *p=calloc(1,sizeof *p);
    if(!p)return NULL;
    p->rate=(float)rate;
    URIDMap *m=feature(features,LV "ext/urid#map");
    if(m){p->profile_key=m->map(m->handle,PLUGIN_URI "#noise-print");p->string_type=m->map(m->handle,LV "ext/atom#String");}
    double sum=0;
    for(unsigned i=0;i<FFT_N;++i) {
        p->window[i]=sinf(PI_F*(i+.5f)/FFT_N);sum+=p->window[i];
        unsigned j=0,x=i;
        for(unsigned k=FFT_N;k>1;k>>=1){j=(j<<1)|(x&1);x>>=1;}
        p->bitrev[i]=(uint16_t)j;
    }
    for(unsigned k=0;k<FFT_N/2;++k) {
        double angle=-6.2831853071795864769*k/FFT_N;
        p->twiddle[k]=(float)cos(angle)+I*(float)sin(angle);
    }
    for(unsigned k=0;k<BINS;++k) {
        float hz=k*p->rate/FFT_N;
        float b=limit(2*log2f(fmaxf(hz,31.25f)/31.25f),0,BANDS-1);
        p->band0[k]=(unsigned char)b;p->frac[k]=b-p->band0[k];p->band[k]=(unsigned char)(b+.5f);
        float n=(float)((k==0||k==FFT_N/2?1:2)/sum);p->norm2[k]=n*n;
        atomic_init(&p->view.profile[k],0);
        p->noise_gain[k]=p->dyn_gain[k]=1;
    }
    atomic_init(&p->view.seq,0);atomic_init(&p->view.valid,0);
    atomic_init(&p->view.capturing,0);atomic_init(&p->view.result,0);
    atomic_init(&p->view.frames,0);atomic_init(&p->view.clear_ack,0);
    for(unsigned b=0;b<BANDS;++b) {
        atomic_init(&p->view.meter_in[b],-160);atomic_init(&p->view.meter_out[b],-160);
        atomic_init(&p->view.meter_noise[b],-160);atomic_init(&p->view.meter_gain[b],0);
        p->eq_smooth[b]=1;
    }
    for(unsigned k=0;k<PORT_COUNT;++k)p->control[k]=specs[k].def;
    p->mix=1;p->trim=1;
    /* The audio callback never locks, so require lock-free float atomics. */
    if(!atomic_is_lock_free(&p->view.profile[0])||!atomic_is_lock_free(&p->view.seq)){free(p);return NULL;}
    return p;
}
static void connect(Handle h,uint32_t k,void *data) {
    Processor *p=h;if(k<PORT_COUNT)p->ports[k]=data;
}
static void activate(Handle h) {
    Processor *p=h;
    memset(p->input,0,sizeof p->input);memset(p->ola,0,sizeof p->ola);
    memset(p->power_env,0,sizeof p->power_env);
    p->pos=0;p->learning=0;p->nlearn=0;
    p->clear_held=0;
    atomic_store(&p->view.capturing,0);
    for(unsigned k=0;k<BINS;++k)p->noise_gain[k]=p->dyn_gain[k]=1;
    for(unsigned b=0;b<BANDS;++b){
        p->eq_smooth[b]=amplitude(read_control(p,P_EQ0+b));
        atomic_store(&p->view.meter_in[b],-160);
        atomic_store(&p->view.meter_out[b],-160);
        atomic_store(&p->view.meter_noise[b],-160);
        atomic_store(&p->view.meter_gain[b],0);
    }
    p->mix=read_control(p,P_MIX)*.01f;
    p->trim=amplitude(read_control(p,P_GAIN));
    p->delta=read_control(p,P_DELTA)>=.5f;
}
static void run(Handle h,uint32_t n) {
    Processor *p=h;
    controls(p);
    if(p->ports[P_LATENCY])*p->ports[P_LATENCY]=FFT_N;
    const float mix=p->control[P_MIX]*.01f,delta=p->control[P_DELTA]>=.5f,trim=amplitude(p->control[P_GAIN]);
    const float a=1-expf(-1/(.012f*p->rate));
    for(unsigned i=0;i<n;++i) {
        unsigned pos=p->pos;
        float in[2]={p->ports[P_IN_L]?p->ports[P_IN_L][i]:0,p->ports[P_IN_R]?p->ports[P_IN_R][i]:0};
        p->mix+=(mix-p->mix)*a;p->delta+=(delta-p->delta)*a;p->trim+=(trim-p->trim)*a;
        for(unsigned c=0;c<2;++c) {
            float dry=p->input[c][pos],wet=p->ola[c][pos];
            /* Aligned dry path, including during delta listening. */
            float merged=dry+(wet-dry)*p->mix;
            float y=(merged+(dry-2*merged)*p->delta)*p->trim;
            if(p->ports[P_OUT_L+c])p->ports[P_OUT_L+c][i]=isfinite(y)?y:0;
            p->input[c][pos]=isfinite(in[c])?limit(in[c],-1e6f,1e6f):0;
            p->ola[c][pos]=0;
        }
        p->pos=(pos+1)&(FFT_N-1);
        if((p->pos&(HOP-1))==0)frame(p);
    }
}
static void deactivate(Handle h) {
    Processor *p=h;
    if(p->learning)finish_capture(p);
}

/* Versioned text made of exact hexadecimal IEEE-754 values. No architecture
 * dependent struct, locale-dependent decimal numbers, or pointers in state.
 * Save may be called in parallel with run(). Audio never waits on the reader. */
static uint32_t bits(float f){uint32_t x;memcpy(&x,&f,4);return x;}
static float unbits(uint32_t x){float f;memcpy(&f,&x,4);return f;}
static int save_state(Handle h,Store store,void *context,uint32_t flags,Features fs) {
    (void)flags;(void)fs;Processor *p=h;
    if(!p->profile_key||!p->string_type)return 4;
    float snapshot[BINS];int valid=0,ok=0;
    for(unsigned retry=0;retry<128;++retry) {
        uint32_t a=atomic_load(&p->view.seq);
        valid=atomic_load(&p->view.valid);
        for(unsigned k=0;k<BINS;++k)snapshot[k]=atomic_load(&p->view.profile[k]);
        if(!(a&1)&&a==atomic_load(&p->view.seq)){ok=1;break;}
    }
    if(!ok)return 1;
    char data[32+8*BINS];
    int n=snprintf(data,sizeof data,"SP1:%08" PRIx32 ":%d:",bits(p->rate),valid);
    if(n<0)return 1;
    if(valid)for(unsigned k=0;k<BINS;++k){snprintf(data+n,9,"%08" PRIx32,bits(snapshot[k]));n+=8;}
    return store(context,p->profile_key,data,(size_t)n+1,p->string_type,3);
}
static int readhex(const char *s,uint32_t *v) {
    uint32_t x=0;
    for(int i=0;i<8;++i){
        unsigned c=(unsigned char)s[i],d;
        if(c>='0'&&c<='9')d=c-'0';
        else if(c>='a'&&c<='f')d=c-'a'+10;
        else if(c>='A'&&c<='F')d=c-'A'+10;
        else return 0;
        x=(x<<4)|d;
    }
    *v=x;return 1;
}
static int restore_state(Handle h,Retrieve get,void *context,uint32_t flags,Features fs) {
    (void)flags;(void)fs;Processor *p=h;
    if(!p->profile_key||!p->string_type)return 4;
    size_t size=0;uint32_t type=0,f=0;
    const char *s=get(context,p->profile_key,&size,&type,&f);
    if(!s){clear_profile(p);return 0;}
    /* Prefix SP1: + 8 hex digits + :[01]: */
    const size_t prefix=15;
    if(size<prefix+1||s[size-1]!=0||type!=p->string_type||strncmp(s,"SP1:",4)||s[12]!=':'||s[14]!=':')return 2;
    uint32_t ratebits=0;
    if(!readhex(s+4,&ratebits))return 2;
    float sr=unbits(ratebits);
    if(!isfinite(sr)||sr<8000||sr>384000)return 2;
    if(s[13]=='0'&&size==prefix+1){clear_profile(p);return 0;}
    if(s[13]!='1'||size!=prefix+8*BINS+1)return 2;
    float old[BINS];
    for(unsigned k=0;k<BINS;++k) {
        uint32_t b;if(!readhex(s+prefix+8*k,&b))return 2;
        old[k]=unbits(b);
        if(!isfinite(old[k])||old[k]<0||old[k]>1e14f)return 2;
    }
    /* Restore in absolute Hz if the project sample rate changes. The
       changed bin bandwidth makes this an approximation; capture anew for
       critical restoration. Do not extrapolate beyond the old Nyquist. */
    for(unsigned k=0;k<BINS;++k){
        float x=k*p->rate/sr;
        if(x>BINS-1)p->noise[k]=0;
        else {
            unsigned i=(unsigned)x,j=i+1<BINS?i+1:i;
            p->noise[k]=old[i]+(x-i)*(old[j]-old[i]);
        }
    }
    publish_profile(p,1);atomic_store(&p->view.result,0);return 0;
}
static const StateInterface state={save_state,restore_state};
static const void *extra(const char *uri) {
    return !strcmp(uri,LV "ext/state#interface")?&state:NULL;
}
static const Descriptor descriptor={PLUGIN_URI,instantiate,connect,activate,run,deactivate,free,extra};
EXPORT const Descriptor *lv2_descriptor(uint32_t i){return i?NULL:&descriptor;}
