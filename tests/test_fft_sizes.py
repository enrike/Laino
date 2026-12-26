#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Regression coverage for every FFT size, latency changes, and profile mapping."""
from test_dsp import Plugin, P, d, N, rms, gain
import numpy as np
rng=np.random.default_rng(167)
sizes=(256,512,1024,2048,4096,8192)
for rate in (44100,48000,96000,192000):
    a=rng.normal(0,.08,(2,max(32768,rate//2))).astype('float32')
    for n in sizes:
        with Plugin(rate,FFT_SIZE=n) as p:
            out=p.process(a,blocks=(1,63,511,128,1000,17))
            err=float(np.max(np.abs(out[:,n:]-a[:,:-n])))
            assert err<2e-6,(rate,n,err)
            assert np.max(np.abs(out[:,:n]))<2e-6
            assert p.ctrl[P['LATENCY']].value==n
    print(f'{rate} Hz: exact delay and unity at 256/512/1024/2048/4096/8192')
# Difference and parallel mix remain aligned at the two extreme resolutions.
for n in (256,8192):
    a=rng.normal(0,.1,(2,48000)).astype('float32')
    with Plugin(48000,FFT_SIZE=n,EQ10=12) as p:wet=p.process(a)
    with Plugin(48000,FFT_SIZE=n,EQ10=12,DELTA=1) as p:diff=p.process(a)
    assert np.max(np.abs(wet[:,n:]+diff[:,n:]-a[:,:-n]))<2e-6
    with Plugin(48000,FFT_SIZE=n,EQ10=12,MIX=0) as p:dry=p.process(a)
    assert np.max(np.abs(dry[:,n:]-a[:,:-n]))<2e-6
print('Mix and Difference are sample-aligned at both FFT extremes')
# Change during processing: reported delay updates immediately; fade prevents
# a direct discontinuity; the steady-state delay is exactly the new size.
with Plugin(48000) as p:
    prev=p.process(np.full((2,25000),.2,dtype='float32'))[:,-1]
    for n in (256,8192,512,2048,1024,4096):
        p.set('FFT_SIZE',n)
        d.run(p.obj,0)
        assert p.ctrl[P['LATENCY']].value==n
        src=np.full((2,25000),.2,dtype='float32')
        y=p.process(src)
        jump=np.max(np.abs(np.diff(np.concatenate([prev[:,None],y],axis=1),axis=1)))
        assert jump<.01,(n,jump)
        assert np.max(np.abs(y[:,n+256:]-.2))<2e-6
        prev=y[:,-1]
print('Live FFT switches: immediate reported latency, short declick and stable output')
# Optional port absent, e.g. a legacy host session.
with Plugin(48000) as p:
    d.connect(p.obj,P['FFT_SIZE'],None)
    d.activate(p.obj)
    a=rng.normal(0,.03,24000).astype('float32')
    y=p.process(a)
    assert p.ctrl[P['LATENCY']].value==4096
    assert np.max(np.abs(y[0,4096:]-a[:-4096]))<2e-6
print('Optional FFT port unconnected: legacy 4096 behavior')
# Native print is preserved across FFT switches, sample-rate changes, and state round-trips.
rate=48000
learn=rng.normal(0,.035,(2,rate*2)).astype('float32')
n=rng.normal(0,.035,(2,rate*2)).astype('float32')
with Plugin(rate,FFT_SIZE=4096,DEPTH=30,BIAS=3) as p:
    native=p.profile(learn)
    for size in (256,512,1024,2048,4096,8192,256,4096):
        p.set('FFT_SIZE',size)
        y=p.process(n)
        assert p.save()[1]==native[1],size
        attenuation=gain(n[:,rate:-size],y[:,rate+size:])
        assert attenuation<-6,(size,attenuation)
        print(f'4096 print -> {size:4d}: noise RMS {attenuation:+.2f} dB; native state unchanged')
    # Change while learning restarts capture; short restart does not replace print.
    p.set('LEARN',1);p.process(learn[:,:20000])
    p.set('FFT_SIZE',512);p.process(learn[:,:1024])
    p.set('LEARN',0);p.process(learn[:,:128])
    assert p.save()[1]==native[1]
# Restore legacy SP1 from Laino 0.2.
key,data,typ,flags=native
legacy=b'SP1:'+data[4:13]+data[18:]
with Plugin(rate,FFT_SIZE=1024,DEPTH=30,BIAS=3) as p:
    p.restore((key,legacy,typ,flags))
    assert p.save()[1]==native[1]
    y=p.process(n)
    assert gain(n[:,rate:-1024],y[:,rate+1024:])<-6
with Plugin(44100,FFT_SIZE=8192,DEPTH=30,BIAS=3) as p:
    p.restore(native)
    assert p.save()[1]==native[1]
    p.process(np.zeros(48000))
print('SP1 migration and cross-rate state preservation: OK')
# A coarse profile can be used after switching finer; recapturing is recommended
# for a narrow tone, but broadband remapping must not amplify noise.
with Plugin(rate,FFT_SIZE=256,DEPTH=30,BIAS=3) as p:
    coarse=p.profile(learn)
    p.set('FFT_SIZE',8192);y=p.process(n)
    assert gain(n[:,rate:-8192],y[:,rate+8192:])<-6
    assert p.save()[1]==coarse[1]
print('Coarse -> fine broadband remap: OK')
print('All variable-resolution tests passed.')
