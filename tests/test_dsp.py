#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Exercise the actual compiled LV2 audio/state ABI, with irregular host blocks."""
import ctypes as C
import sys, math, time, re
from pathlib import Path
import numpy as np
root=Path(__file__).resolve().parents[1]
name=(root/'NAME').read_text().strip()
bundle=root/(name+'.lv2')
N=4096
P={n:i for i,n in enumerate(re.findall(r'^ P_(\w+),$',(root/'src/ports.h').read_text(),re.M))}
COUNT=len(P)
V=C.c_void_p; U=C.c_uint32; F=C.c_float; S=C.c_char_p
class Feature(C.Structure):
    _fields_=[('uri',S),('data',V)]
FP=C.POINTER(Feature)
FS=C.POINTER(FP)
class Descriptor(C.Structure):pass
DP=C.POINTER(Descriptor)
Descriptor._fields_=[
 ('uri',S),('instantiate',C.CFUNCTYPE(V,DP,C.c_double,S,FS)),
 ('connect',C.CFUNCTYPE(None,V,U,V)),('activate',C.CFUNCTYPE(None,V)),
 ('run',C.CFUNCTYPE(None,V,U)),('deactivate',C.CFUNCTYPE(None,V)),
 ('cleanup',C.CFUNCTYPE(None,V)),('extra',C.CFUNCTYPE(V,S))]
MAP=C.CFUNCTYPE(U,V,S)
class Map(C.Structure):_fields_=[('handle',V),('map',MAP)]
STORE=C.CFUNCTYPE(C.c_int,V,U,V,C.c_size_t,U,U)
GET=C.CFUNCTYPE(V,V,U,C.POINTER(C.c_size_t),C.POINTER(U),C.POINTER(U))
class State(C.Structure):
    _fields_=[('save',C.CFUNCTYPE(C.c_int,V,STORE,V,U,FS)),
              ('restore',C.CFUNCTYPE(C.c_int,V,GET,V,U,FS))]
lib=C.CDLL(str(bundle/'processor.so'))
lib.lv2_descriptor.argtypes=[U];lib.lv2_descriptor.restype=DP
desc=lib.lv2_descriptor(0);assert desc and not lib.lv2_descriptor(1)
d=desc.contents
state=C.cast(d.extra(b'http://lv2plug.in/ns/ext/state#interface'),C.POINTER(State)).contents
defaults={'DEPTH':24,'BIAS':3,'RESPONSE':100,'THRESHOLD':-45,'RATIO':3,'RANGE':24,'MIX':100,'FFT_SIZE':4096}
class Plugin:
    def __init__(self,rate=48000,**settings):
        self.rate=rate;self.ids={}
        def mapfn(_,uri):
            if uri not in self.ids:self.ids[uri]=len(self.ids)+1
            return self.ids[uri]
        self.mapfn=MAP(mapfn);self.map=Map(None,self.mapfn)
        self.feature=Feature(b'http://lv2plug.in/ns/ext/urid#map',C.cast(C.pointer(self.map),V))
        self.features=(FP*2)(C.pointer(self.feature),None)
        self.obj=d.instantiate(desc,rate,str(bundle).encode(),self.features);assert self.obj
        self.ctrl=[F(defaults.get(n,0)) for n in P]
        for j in range(4,COUNT):d.connect(self.obj,j,C.cast(C.byref(self.ctrl[j]),V))
        for k,v in settings.items():self.set(k,v)
        d.activate(self.obj)
    def close(self):
        if self.obj:d.deactivate(self.obj);d.cleanup(self.obj);self.obj=None
    def __enter__(self):return self
    def __exit__(self,*_):self.close()
    def set(self,k,v):self.ctrl[P[k]].value=v
    def process(self,a,blocks=(257,64,1024,113,512)):
        a=np.asarray(a,dtype='float32')
        if a.ndim==1:a=np.stack([a,a])
        assert a.shape[0]==2
        y=np.empty_like(a)
        pos=0;i=0
        while pos<a.shape[1]:
            n=min(blocks[i%len(blocks)],a.shape[1]-pos)
            for c in range(2):
                d.connect(self.obj,c,V(a[c,pos:].ctypes.data))
                d.connect(self.obj,2+c,V(y[c,pos:].ctypes.data))
            d.run(self.obj,n);pos+=n;i+=1
        assert np.isfinite(y).all()
        assert self.ctrl[P['LATENCY']].value==self.ctrl[P['FFT_SIZE']].value
        return y
    def save(self):
        data=[]
        @STORE
        def put(_,key,ptr,n,typ,flags):
            data.append((key,C.string_at(ptr,n),typ,flags));return 0
        assert state.save(self.obj,put,None,0,self.features)==0
        assert len(data)==1
        return data[0]
    def restore(self,s,expected=0):
        key,data,typ,flags=s
        buf=C.create_string_buffer(data)
        @GET
        def get(_,k,n,t,f):
            assert k==key
            n[0]=len(data);t[0]=typ;f[0]=flags
            return C.addressof(buf)
        ans=state.restore(self.obj,get,None,0,self.features)
        assert ans==expected,(ans,expected)
    def profile(self,noise):
        self.set('LEARN',1);self.process(noise)
        self.set('LEARN',0);self.process(np.zeros(128))
        s=self.save();assert s[1][18:19]==b'1'
        return s

def rms(x):return np.sqrt(np.mean(np.asarray(x,dtype='float64')**2))
def gain(x,y):return 20*np.log10(max(rms(y),1e-16)/max(rms(x),1e-16))
def tone(f,amp,rate,duration=2):return amp*np.sin(2*np.pi*f*np.arange(round(rate*duration))/rate)
def tone_gain(y,x,rate):
    # Last half-second, exact delayed comparison.
    a=y[0,-rate//2:];b=x[-rate//2-N:-N]
    return gain(b,a)
def snr(x,y):
    # Least squares fit for preserved desired tone; report residual power.
    coeff=float(np.dot(x,y)/np.dot(x,x));err=y-x*coeff
    return 20*np.log10(rms(x*coeff)/max(rms(err),1e-16)),20*np.log10(abs(coeff))

if __name__=="__main__":
    rng=np.random.default_rng(42)
    t0=time.monotonic()
    for rate in (44100,48000,96000):
        a=rng.normal(0,.1,(2,rate)).astype('float32')
        with Plugin(rate) as p:
            y=p.process(a)
            err=float(np.max(np.abs(y[:,N:]-a[:,:-N])))
            assert err<2e-6,(rate,err)
            assert np.max(np.abs(y[:,:N]))<2e-6
            print(f'Transparency {rate} Hz, 4096-sample alignment: max error {err:.3g}')
    rate=48000
    with Plugin(rate,EQ10=6) as p:
        x=tone(1000,.1,rate);y=p.process(x);g=tone_gain(y,x,rate)
        assert 5.5<g<6.2,g
        print(f'EQ 1 kHz band +6 dB: {g:+.2f} dB')
        x=tone(4000,.1,rate);y=p.process(x);g=tone_gain(y,x,rate)
        assert abs(g)<.2,g
        print(f'Unchanged 4 kHz band: {g:+.2f} dB')
    with Plugin(rate,DYN_MODE=1,THRESHOLD=-40,RANGE=24,RATIO=3) as p:
        x=tone(1000,.001,rate);g=tone_gain(p.process(x),x,rate)
        assert -24.2<g<-23.5,g
        print(f'Gate, quiet signal: {g:+.2f} dB')
        x=tone(1000,.3,rate);g=tone_gain(p.process(x),x,rate)
        assert -1<g<.3,g
        print(f'Gate, loud signal: {g:+.2f} dB')
    with Plugin(rate,DYN_MODE=2,THRESHOLD=-30,RATIO=4,RANGE=60) as p:
        x=tone(1000,.4,rate);g=tone_gain(p.process(x),x,rate)
        assert -20<g<-9,g
        print(f'Spectral compressor: {g:+.2f} dB')
    noise=rng.normal(0,.035,(2,rate*3)).astype('float32')
    with Plugin(rate,DEPTH=30,BIAS=3) as p:
        profile=p.profile(noise)
        n=rng.normal(0,.035,(2,rate*3)).astype('float32')
        y=p.process(n)
        reduction=gain(n[:,rate:-N],y[:,rate+N:])
        assert reduction<-10,reduction
        print(f'Learned broadband noise: {reduction:+.2f} dB RMS reduction')
        wanted=tone(1000,.12,rate,3).astype('float32')
        mixed=np.stack([wanted,wanted])+n
        y=p.process(mixed)
        ref=wanted[rate:-N]
        base,tone0=snr(ref,mixed[0,rate:-N])
        after,tone1=snr(ref,y[0,rate+N:])
        print(f'Tone + broadband noise SNR: {base:.2f} -> {after:.2f} dB; tone change {tone1:+.2f} dB')
        assert after-base>6 and abs(tone1)<2,(base,after,tone1)
        # A too-short capture must not delete the previous profile.
        p.set('LEARN',1);p.process(np.zeros(2048));p.set('LEARN',0);p.process(np.zeros(128))
        assert p.save()[1]==profile[1]
        # Explicit clear should remove the profile.
        p.set('CLEAR',1);p.process(np.zeros(128));p.set('CLEAR',0);p.process(np.zeros(128))
        assert p.save()[1][18:19]==b'0'
    with Plugin(rate,DEPTH=30,BIAS=3) as p:
        p.restore(profile)
        assert p.save()[1]==profile[1]
        print('Noise profile state round-trip: byte exact')
        n=rng.normal(0,.03,(2,rate*2)).astype('float32')
        wet=p.process(n)
    with Plugin(rate,DEPTH=30,BIAS=3,DELTA=1) as p:
        p.restore(profile)
        res=p.process(n)
        err=np.max(np.abs(wet[:,N:]+res[:,N:]-n[:,:-N]))
        assert err<1e-6,err
        print(f'Difference + processed = delayed dry: max error {err:.3g}')
    with Plugin(rate,DEPTH=30,BIAS=3,MIX=0) as p:
        p.restore(profile)
        y=p.process(n)
        assert np.max(np.abs(y[:,N:]-n[:,:-N]))<1e-6
    with Plugin(44100) as p:
        p.restore(profile)
        assert p.save()[1]==profile[1]
        p.process(np.zeros(9000))
        key,data,typ,flags=profile
        p.restore((key,data[:-2]+b'!\0',typ,flags),expected=2)
        print('Cross-rate state restoration and malformed-state rejection: OK')
    # tonal noise test with adjacent useful tone
    h=tone(60,.025,rate,3)+tone(120,.012,rate,3)
    with Plugin(rate,DEPTH=36,BIAS=6) as p:
        p.profile(h)
        sig=tone(1500,.1,rate,3)
        y=p.process(h+sig)[0,rate+N:]
        base,_=snr(sig[rate:-N],(h+sig)[rate:-N]);after,tg=snr(sig[rate:-N],y)
        print(f'Hum + tone SNR: {base:.2f} -> {after:.2f} dB; tone change {tg:+.2f} dB')
        assert after-base>10 and abs(tg)<1
    with Plugin(rate,CROSS=100) as p:
        x=np.stack([tone(1000,.1,rate),tone(1000,.15,rate)])
        y=p.process(x)
        assert np.max(np.abs(y[0]-y[1]))<1e-6
        assert rms(y[0,N:])<.2
        print('Cross texture: shared stereo spectrum, bounded level')
    # Real-time benchmark with variable host block sizes (includes Python overhead).
    with Plugin(rate) as p:
        x=rng.normal(0,.05,(2,rate*5)).astype('float32')
        start=time.monotonic();p.process(x);elapsed=time.monotonic()-start
        print(f'5 s stereo processing: {elapsed:.3f} s wall time ({5/elapsed:.1f}x real time)')
        assert elapsed<5
    print(f'All audio/state tests passed ({time.monotonic()-t0:.2f} s).')
