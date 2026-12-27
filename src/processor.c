/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "processor.h"
#include <stdlib.h>
#include <stdio.h>
#include <inttypes.h>
#include <float.h>

static void fft(const FFTPlan *plan,Complex *x,int inverse) {
    unsigned n=plan->n;
    for(unsigned i=0;i<n;++i) {
        unsigned j=plan->bitrev[i];
        if(j>i){Complex t=x[i];x[i]=x[j];x[j]=t;}
    }
    for(unsigned step=2;step<=n;step*=2) {
        unsigned half=step/2, stride=n/step;
        for(unsigned base=0;base<n;base+=step)
            for(unsigned j=0;j<half;++j) {
                Complex w=plan->twiddle[j*stride];
                if(inverse)w=cx_conj(w);
                Complex a=x[base+j],b=cx_mul(w,x[base+j+half]);
                x[base+j]=cx_add(a,b);x[base+j+half]=cx_sub(a,b);
            }
    }
}

static void prepare_plan(FFTPlan *plan,unsigned n,float rate) {
    plan->n=n;plan->hop=n/4;plan->bins=n/2+1;
    double sum=0;
    for(unsigned i=0;i<n;++i) {
        plan->window[i]=sinf(PI_F*(i+.5f)/n);sum+=plan->window[i];
        unsigned j=0,x=i;
        for(unsigned k=n;k>1;k>>=1){j=(j<<1)|(x&1);x>>=1;}
        plan->bitrev[i]=(uint16_t)j;
    }
    for(unsigned k=0;k<n/2;++k) {
        double angle=-6.2831853071795864769*k/n;
        plan->twiddle[k]=cx((float)cos(angle),(float)sin(angle));
    }
    for(unsigned k=0;k<plan->bins;++k) {
        float hz=k*rate/n;
        float b=limit(2*log2f(fmaxf(hz,31.25f)/31.25f),0,BANDS-1);
        plan->band0[k]=(unsigned char)b;plan->frac[k]=b-plan->band0[k];
        plan->band[k]=(unsigned char)(b+.5f);
        float norm=(float)((k==0||k==n/2?1:2)/sum);plan->norm2[k]=norm*norm;
    }
}

/* Rebin the immutable capture by overlap of frequency cells. For flat noise,
 * per-bin power scales with bandwidth. A narrow tonal print learned at a
 * coarser resolution cannot reveal its exact frequency at a finer resolution.
 * Do not extrapolate beyond the original Nyquist or accumulate resampling error.
 */
static void remap_print(Processor *p) {
    unsigned n=p->plan->n,bins=p->plan->bins;
    memset(p->noise,0,sizeof p->noise);
    if(!p->use_profile)return;
    if(n==p->print_n&&p->rate==p->print_rate){
        memcpy(p->noise,p->print,bins*sizeof(float));return;
    }
    unsigned old_last=p->print_n/2;
    double old_step=(double)p->print_rate/p->print_n,new_step=(double)p->rate/n;
    double old_nyquist=p->print_rate*.5,new_nyquist=p->rate*.5;
    for(unsigned k=0;k<bins;++k){
        double lo=fmax(0,(k-.5)*new_step),hi=fmin(fmin(new_nyquist,old_nyquist),(k+.5)*new_step);
        if(hi<=lo)continue;
        unsigned i=(unsigned)floor(lo/old_step+.5);
        double total=0;
        for(;i<=old_last;++i){
            double a=fmax(0,(i-.5)*old_step),b=fmin(old_nyquist,(i+.5)*old_step);
            if(a>=hi)break;
            double overlap=fmax(0,fmin(b,hi)-fmax(a,lo));
            double value=p->print[i]*(i==0||i==old_last?4.:1.);
            total+=value*overlap/old_step;
        }
        /* DC and Nyquist have half-width cells and one-sided amplitude normalization. */
        p->noise[k]=(float)(total*(k==0||k==bins-1?.5:1.));
    }
}

static void publish_profile(Processor *p,int valid) {
    p->use_profile=valid;
    remap_print(p);
    atom_inc_u(&p->view.seq);
    atom_store_u(&p->view.print_n,p->print_n);
    atom_store_f(&p->view.print_rate,p->print_rate);
    unsigned bins=p->print_n/2+1;
    for(unsigned k=0;k<bins;++k)atom_store_f(&p->view.profile[k],valid?p->print[k]:0);
    atom_store_i(&p->view.valid,valid);
    atom_inc_u(&p->view.seq);
}
static void begin_capture(Processor *p) {
    p->nlearn=0;p->learn_samples=0;p->warmup=4;
    memset(p->learned,0,sizeof p->learned);
    p->learning=1;
    atom_store_i(&p->view.result,0);
    atom_store_i(&p->view.frames,0);
    atom_store_i(&p->view.capturing,1);
}
static void finish_capture(Processor *p) {
    float maxp=0;
    for(unsigned k=0;k<p->plan->bins;++k) maxp=fmaxf(maxp,p->learned[k]);
    if(p->nlearn>=8 && p->learn_samples>=(unsigned)(p->rate*.15f) && maxp>1e-12f) {
        /* Average power, not peak-hold: less bias from isolated noise spikes. */
        p->print_n=p->plan->n;p->print_rate=p->rate;
        memcpy(p->print,p->learned,p->plan->bins*sizeof(float));
        publish_profile(p,1);
        atom_store_i(&p->view.result,1);
    } else {
        /* A short or silent capture must not overwrite an existing print. */
        atom_store_i(&p->view.result,-1);
    }
    p->learning=0;
    atom_store_i(&p->view.capturing,0);
}
static void clear_profile(Processor *p) {
    memset(p->print,0,sizeof p->print);
    p->print_n=FFT_DEFAULT;p->print_rate=p->rate;
    publish_profile(p,0);
    atom_store_i(&p->view.result,0);
    if(p->learning)begin_capture(p);
}

static float read_control(Processor *p,unsigned k) {
    return p->ports[k]?safe_control(k,*p->ports[k]):specs[k].def;
}
static void reset_history(Processor *p,unsigned index,int transition) {
    p->plan=&p->plans[index];
    unsigned n=p->plan->n;
    if(transition){
        p->old_tail[0]=p->last_y[0];p->old_tail[1]=p->last_y[1];
        p->fade_len=(unsigned)fmaxf(1,fminf(p->rate*.005f,n*.5f));
        p->transition_pos=0;p->transition_len=n+p->fade_len;
        /* A partially learned spectrum must never mix FFT resolutions. */
        if(p->learning)begin_capture(p);
    }else{
        p->transition_len=p->transition_pos=0;
        p->last_y[0]=p->last_y[1]=0;
    }
    memset(p->input,0,sizeof p->input);memset(p->ola,0,sizeof p->ola);
    memset(p->power_env,0,sizeof p->power_env);
    p->pos=0;
    for(unsigned k=0;k<p->plan->bins;++k)p->noise_gain[k]=p->dyn_gain[k]=1;
    remap_print(p);
    p->meter_was_active=0;
    /* Publish the selected delay and clear the old-resolution display. */
    atom_store_u(&p->view.fft_n,n);
    for(unsigned b=0;b<BANDS;++b){
        atom_store_f(&p->view.meter_in[b],-160);
        atom_store_f(&p->view.meter_out[b],-160);
        atom_store_f(&p->view.meter_noise[b],-160);
        atom_store_f(&p->view.meter_gain[b],0);
    }
}

static void controls(Processor *p) {
    for(unsigned k=P_LEARN;k<P_LATENCY;++k) p->control[k]=read_control(p,k);
    int learn=p->control[P_LEARN]>=.5f,clear=p->control[P_CLEAR]>=.5f;
    if(learn&&!p->learning)begin_capture(p);
    if(!learn&&p->learning)finish_capture(p);
    if(clear&&!p->clear_held){clear_profile(p);atom_inc_i(&p->view.clear_ack);}
    p->clear_held=clear;
    unsigned index=fft_index(read_control(p,P_FFT_SIZE));
    p->control[P_FFT_SIZE]=(float)fft_size(index);
    if(p->plan!=&p->plans[index])reset_history(p,index,1);
}

static void frame(Processor *p) {
    const FFTPlan *plan=p->plan;
    const unsigned n=plan->n,bins=plan->bins;
    const float dt=plan->hop/p->rate;
    /* UI heartbeat expires in audio time even if a host caches the editor. */
    const unsigned epoch=atom_load_u(&p->view.meter_epoch);
    if(!atom_load_u(&p->view.meter_viewers))p->meter_left=0;
    else if(epoch!=p->meter_epoch)p->meter_left=(unsigned)(2*p->rate);
    p->meter_epoch=epoch;
    const int meter=p->meter_left>0;
    p->meter_left=p->meter_left>plan->hop?p->meter_left-plan->hop:0;
    /* Match the original 4096@48k envelope time constants at every hop size. */
    const float ref=1024.f/48000;
    const float env_rise=1-powf(.28f,dt/ref),env_fall=1-powf(.77f,dt/ref);
    const float neighbor=.16f*fminf(1,n/4096.f);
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
        if(meter)atten[b]=1;
    }
    for(unsigned c=0;c<2;++c) {
        for(unsigned i=0;i<n;++i) p->x[c][i]=cx(plan->window[i]*p->input[c][(p->pos+i)&(n-1)],0);
        fft(plan,p->x[c],0);
    }
    int collect=p->learning&&p->warmup==0;
    if(p->learning&&p->warmup)p->warmup--;
    if(collect&&p->nlearn<1000000000U)p->nlearn++;
    if(collect&&p->learn_samples<0x7fffffffu)p->learn_samples+=plan->hop;
    /* Stereo-linked estimates: both channels get the same mask. */
    for(unsigned k=0;k<bins;++k) {
        float power=fmaxf(magnitude2(p->x[0][k]),magnitude2(p->x[1][k]))*plan->norm2[k];
        if(meter){
            unsigned b=plan->band[k];
            in[b]=fmaxf(in[b],power);
            noise[b]=fmaxf(noise[b],p->noise[k]);
        }
        if(collect)p->learned[k]+=(power-p->learned[k])/p->nlearn;
        /* Short, asymmetric power envelope retains transients, but reduces
           dependence on single stochastic FFT frames. */
        float old=p->power_env[k];
        p->power_env[k]=old+(power-old)*(power>old?env_rise:env_fall);
        float g=1;
        if(!p->learning&&p->use_profile&&depth>0) {
            /* Bounded power-domain spectral subtraction. */
            float est=p->noise[k]*bias;
            if(est>1e-17f)g=sqrtf(limit(1-est/fmaxf(p->power_env[k],1e-17f),floor2,1));
        }
        p->wanted[k]=g;
    }
    if(collect)atom_store_i(&p->view.frames,(int)p->nlearn);
    for(unsigned k=0;k<bins;++k) {
        unsigned lo=k?k-1:k,hi=k+1<bins?k+1:k;
        /* Narrow three-bin mask regularization, only in the attenuation path. */
        float want=neighbor*p->wanted[lo]+(1-2*neighbor)*p->wanted[k]+neighbor*p->wanted[hi];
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
        unsigned b0=plan->band0[k],b1=b0+1<BANDS?b0+1:b0;
        float eq=p->eq_smooth[b0]+plan->frac[k]*(p->eq_smooth[b1]-p->eq_smooth[b0]);
        float mask=p->learning?1:g*dg*eq;
        Complex l=cx_scale(p->x[0][k],mask),r=cx_scale(p->x[1][k],mask);
        if(cross>0&&!p->learning) {
            /* Creative stereo crossing: sum phases, harmonic-mean magnitude.
               The magnitude is bounded by the two input magnitudes; this
               avoids the unbounded level dependence of raw multiplication. */
            float lm=sqrtf(magnitude2(l)),rm=sqrtf(magnitude2(r));
            Complex texture=(lm+rm>1e-20f)?cx_scale(cx_mul(l,r),2/(lm+rm)):cx(0,0);
            l=cx_add(l,cx_scale(cx_sub(texture,l),cross));r=cx_add(r,cx_scale(cx_sub(texture,r),cross));
        }
        if(k==0||k==n/2){l.im=0;r.im=0;}
        p->x[0][k]=l;p->x[1][k]=r;
        if(k!=0&&k!=n/2){p->x[0][n-k]=cx_conj(l);p->x[1][n-k]=cx_conj(r);}
        if(meter){
            unsigned b=plan->band[k];
            out[b]=fmaxf(out[b],fmaxf(magnitude2(l),magnitude2(r))*plan->norm2[k]);
            atten[b]=fminf(atten[b],g*dg);
        }
    }
    for(unsigned c=0;c<2;++c) {
        fft(plan,p->x[c],1);
        for(unsigned i=0;i<n;++i)
            p->ola[c][(p->pos+i)&(n-1)]+=p->x[c][i].re*plan->window[i]/(2*n);
    }
    const float decay=dt*24;
    if(meter)for(unsigned b=0;b<BANDS;++b) {
        float x=power_db(in[b]),y=power_db(out[b]);
        if(p->meter_was_active){
            x=fmaxf(x,atom_load_f(&p->view.meter_in[b])-decay);
            y=fmaxf(y,atom_load_f(&p->view.meter_out[b])-decay);
        }
        atom_store_f(&p->view.meter_in[b],x);
        atom_store_f(&p->view.meter_out[b],y);
        atom_store_f(&p->view.meter_noise[b],power_db(noise[b]));
        atom_store_f(&p->view.meter_gain[b],20*log10f(fmaxf(atten[b],1e-8f)));
    }
    p->meter_was_active=meter;
}

static Handle instantiate(const Descriptor *d,double rate,const char *path,Features features) {
    (void)d;(void)path;
    if(!isfinite(rate)||rate<8000||rate>384000)return NULL;
    Processor *p=calloc(1,sizeof *p);
    if(!p)return NULL;
    p->rate=(float)rate;
    URIDMap *m=feature(features,LV "ext/urid#map");
    if(m){p->profile_key=m->map(m->handle,PLUGIN_URI "#noise-print");p->string_type=m->map(m->handle,LV "ext/atom#String");}
    for(unsigned i=0;i<FFT_CHOICES;++i)prepare_plan(&p->plans[i],fft_size(i),p->rate);
    p->plan=&p->plans[fft_index(FFT_DEFAULT)];
    p->print_n=FFT_DEFAULT;p->print_rate=p->rate;
    for(unsigned k=0;k<MAX_BINS;++k){
        atom_init_f(&p->view.profile[k],0);
        p->noise_gain[k]=p->dyn_gain[k]=1;
    }
    atom_init_u(&p->view.fft_n,FFT_DEFAULT);
    atom_init_f(&p->view.sample_rate,p->rate);
    atom_init_u(&p->view.print_n,FFT_DEFAULT);
    atom_init_f(&p->view.print_rate,p->rate);
    atom_init_u(&p->view.seq,0);atom_init_i(&p->view.valid,0);
    atom_init_u(&p->view.meter_viewers,0);atom_init_u(&p->view.meter_epoch,0);
    atom_init_i(&p->view.capturing,0);atom_init_i(&p->view.result,0);
    atom_init_i(&p->view.frames,0);atom_init_i(&p->view.clear_ack,0);
    for(unsigned b=0;b<BANDS;++b) {
        atom_init_f(&p->view.meter_in[b],-160);atom_init_f(&p->view.meter_out[b],-160);
        atom_init_f(&p->view.meter_noise[b],-160);atom_init_f(&p->view.meter_gain[b],0);
        p->eq_smooth[b]=1;
    }
    for(unsigned k=0;k<PORT_COUNT;++k)p->control[k]=specs[k].def;
    p->mix=1;p->trim=1;
    /* The audio callback never locks, so require lock-free float atomics. */
    if(!atom_lockfree(&p->view.profile[0])||!atom_lockfree(&p->view.seq)){free(p);return NULL;}
    return p;
}
static void connect(Handle h,uint32_t k,void *data) {
    Processor *p=h;if(k<PORT_COUNT)p->ports[k]=data;
}
static void activate(Handle h) {
    Processor *p=h;
    p->learning=0;p->nlearn=0;p->learn_samples=0;p->clear_held=0;
    atom_store_i(&p->view.capturing,0);
    reset_history(p,fft_index(read_control(p,P_FFT_SIZE)),0);
    for(unsigned b=0;b<BANDS;++b)p->eq_smooth[b]=amplitude(read_control(p,P_EQ0+b));
    p->mix=read_control(p,P_MIX)*.01f;
    p->trim=amplitude(read_control(p,P_GAIN));
    p->delta=read_control(p,P_DELTA)>=.5f;
    if(p->ports[P_LATENCY])*p->ports[P_LATENCY]=(float)p->plan->n;
}
EXPORT int laino_set_rate(Handle h,double rate) {
    Processor *p=h;
    if(!p||!isfinite(rate)||rate<8000||rate>384000)return 0;
    if(p->rate==(float)rate)return 1;
    p->rate=(float)rate;
    for(unsigned i=0;i<FFT_CHOICES;++i)prepare_plan(&p->plans[i],fft_size(i),p->rate);
    atom_store_f(&p->view.sample_rate,p->rate);
    if(p->learning){p->learning=0;atom_store_i(&p->view.capturing,0);}
    reset_history(p,fft_index(read_control(p,P_FFT_SIZE)),0);
    if(p->ports[P_LATENCY])*p->ports[P_LATENCY]=(float)p->plan->n;
    return 1;
}
static void run(Handle h,uint32_t n) {
    Processor *p=h;
    controls(p);
    const unsigned size=p->plan->n,hop=p->plan->hop;
    if(p->ports[P_LATENCY])*p->ports[P_LATENCY]=(float)size;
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
            if(p->transition_pos<p->transition_len){
                unsigned t=p->transition_pos;
                if(t<p->fade_len)y=p->old_tail[c]*(1-(float)(t+1)/p->fade_len);
                else if(t<size)y=0;
                else y*=limit((float)(t-size+1)/p->fade_len,0,1);
            }
            y=isfinite(y)?y:0;
            p->last_y[c]=y;
            if(p->ports[P_OUT_L+c])p->ports[P_OUT_L+c][i]=y;
            p->input[c][pos]=isfinite(in[c])?limit(in[c],-1e6f,1e6f):0;
            p->ola[c][pos]=0;
        }
        if(p->transition_pos<p->transition_len)p->transition_pos++;
        p->pos=(pos+1)&(size-1);
        if((p->pos&(hop-1))==0)frame(p);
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
    float snapshot[MAX_BINS],sr=0;unsigned size=0;int valid=0,ok=0;
    for(unsigned retry=0;retry<128;++retry) {
        uint32_t a=atom_load_u(&p->view.seq);
        valid=atom_load_i(&p->view.valid);
        size=atom_load_u(&p->view.print_n);sr=atom_load_f(&p->view.print_rate);
        if(!valid_fft(size))continue;
        if(valid)for(unsigned k=0;k<size/2+1;++k)snapshot[k]=atom_load_f(&p->view.profile[k]);
        if(!(a&1)&&a==atom_load_u(&p->view.seq)){ok=1;break;}
    }
    if(!ok)return 1;
    char data[40+8*MAX_BINS];
    int n=snprintf(data,sizeof data,"SP2:%08" PRIx32 ":%04x:%d:",bits(sr),size,valid);
    if(n<0)return 1;
    if(valid)for(unsigned k=0;k<size/2+1;++k){snprintf(data+n,9,"%08" PRIx32,bits(snapshot[k]));n+=8;}
    return store(context,p->profile_key,data,(size_t)n+1,p->string_type,3);
}

static int readhex(const char *s,unsigned count,uint32_t *v) {
    uint32_t x=0;
    for(unsigned i=0;i<count;++i){
        unsigned c=(unsigned char)s[i],d;
        if(c>='0'&&c<='9')d=c-'0';
        else if(c>='a'&&c<='f')d=c-'a'+10;
        else if(c>='A'&&c<='F')d=c-'A'+10;
        else return 0;
        x=(x<<4)|d;
    }
    *v=x;return 1;
}
/* Decode without mutating the processor. Reused by the VST3 state reader. */
static int decode_print(const char *s,size_t size,unsigned *fft,float *rate,int *valid,float *old){
    if(!s||size<16||s[size-1]!=0||s[12]!=':')return 0;
    uint32_t nb=FFT_DEFAULT,ratebits=0;
    size_t prefix=15,valid_i=13;
    if(!strncmp(s,"SP2:",4)){
        prefix=20;valid_i=18;
        if(size<prefix+1||s[17]!=':'||!readhex(s+13,4,&nb)||!valid_fft(nb))return 0;
    }else if(strncmp(s,"SP1:",4))return 0;
    if(s[prefix-1]!=':'||!readhex(s+4,8,&ratebits))return 0;
    float sr=unbits(ratebits);
    if(!isfinite(sr)||sr<8000||sr>384000)return 0;
    *fft=nb;*rate=sr;
    if(s[valid_i]=='0'&&size==prefix+1){*valid=0;return 1;}
    unsigned bins=nb/2+1;
    if(s[valid_i]!='1'||size!=prefix+8*bins+1)return 0;
    for(unsigned k=0;k<bins;++k) {
        uint32_t b;if(!readhex(s+prefix+8*k,8,&b))return 0;
        float value=unbits(b);
        if(!isfinite(value)||value<0||value>1e14f)return 0;
        if(old)old[k]=value;
    }
    *valid=1;return 1;
}
EXPORT int laino_validate_profile(const char *s,size_t size) {
    unsigned n;float sr;int valid;
    return decode_print(s,size,&n,&sr,&valid,NULL);
}
static int restore_state(Handle h,Retrieve get,void *context,uint32_t flags,Features fs) {
    (void)flags;(void)fs;Processor *p=h;
    if(!p->profile_key||!p->string_type)return 4;
    size_t size=0;uint32_t type=0,f=0;
    const char *s=get(context,p->profile_key,&size,&type,&f);
    if(!s){p->learning=0;atom_store_i(&p->view.capturing,0);clear_profile(p);return 0;}
    unsigned nb=0;float sr=0;int valid=0;
    float old[MAX_BINS];
    if(type!=p->string_type||!decode_print(s,size,&nb,&sr,&valid,old))return 2;
    p->learning=0;atom_store_i(&p->view.capturing,0);
    if(!valid){clear_profile(p);return 0;}
    p->print_n=nb;p->print_rate=sr;
    memcpy(p->print,old,(nb/2+1)*sizeof(float));
    publish_profile(p,1);atom_store_i(&p->view.result,0);return 0;
}
static const StateInterface state={save_state,restore_state};
static const void *extra(const char *uri) {
    return !strcmp(uri,LV "ext/state#interface")?&state:NULL;
}
static const Descriptor descriptor={PLUGIN_URI,instantiate,connect,activate,run,deactivate,free,extra};
EXPORT const Descriptor *lv2_descriptor(uint32_t i){return i?NULL:&descriptor;}
