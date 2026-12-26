#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import sys
from pathlib import Path
src = Path(__file__).resolve().parent
root = src.parent
name = (root/'NAME').read_text().strip()
slug = name.lower().replace(" ","-")
uri = f"urn:{slug}:spectral:1"
bundle = root/(name+'.lv2')
bundle.mkdir(exist_ok=True)
# Embed a PNG conversion of the actual ixi audio logo (no runtime asset path).
logo=(root/'assets/ixi_logo.png').read_bytes()
(src/'ixi_logo.h').write_text('/* Embedded ixi audio logo; original asset in assets/. */\n'
  +'static const unsigned char ixi_png[] = {\n'
  +',\n'.join('    '+', '.join('0x%02x'%x for x in logo[i:i+12]) for i in range(0,len(logo),12))
  +'\n};\n')

# id, symbol, label, default, min, max, flags
ports = [
 ('IN_L','in_l','Input L',0,0,0,'audio-in'),('IN_R','in_r','Input R',0,0,0,'audio-in'),
 ('OUT_L','out_l','Output L',0,0,0,'audio-out'),('OUT_R','out_r','Output R',0,0,0,'audio-out'),
 ('LEARN','learn','Capture noise print',0,0,1,'toggle manual'),
 ('CLEAR','clear','Clear noise print',0,0,1,'toggle manual'),
 ('DEPTH','depth','Noise reduction (dB)',24,0,60,'db'),
 ('BIAS','bias','Noise sensitivity (dB)',3,-12,18,'db'),
 ('RESPONSE','response','Response (ms)',100,20,500,'ms'),
 ('DYN_MODE','dyn_mode','Dynamics',0,0,2,'mode'),
 ('THRESHOLD','threshold','Threshold per FFT bin (dBFS)',-45,-100,0,'db'),
 ('RATIO','ratio','Dynamics ratio',3,1,12,''),
 ('RANGE','range','Dynamics range (dB)',24,0,60,'db'),
 ('CROSS','cross','Cross texture (%)',0,0,100,'pct'),
 ('MIX','mix','Processed mix (%)',100,0,100,'pct'),
 ('DELTA','delta','Listen to difference',0,0,1,'toggle'),
 ('GAIN','gain','Output trim (dB)',0,-24,24,'db'),
]
freqs=[31.25*2**(i/2) for i in range(19)]
def freq_label(f):
 return (f"{f/1000:.2g}k" if f>=1000 else f"{f:.0f}")
for i,f in enumerate(freqs):
 ports.append((f'EQ{i}',f'eq_{i+1:02}',f'Shape {freq_label(f)} Hz (dB)',0,-24,24,'db'))
ports.append(('LATENCY','latency','Latency',4096,256,8192,'latency'))
# Append rather than insert: all 0.2 port indices remain stable.
ports.append(('FFT_SIZE','fft_size','FFT size',4096,256,8192,'fft manual'))
header = ['/* SPDX-License-Identifier: GPL-3.0-or-later */','#ifndef SPECTRAL_PORTS_H','#define SPECTRAL_PORTS_H',
 f'#define APP_NAME "{name}"',f'#define PLUGIN_URI "{uri}"','#define UI_URI PLUGIN_URI "#ui"','#define BANDS 19',
 'enum Port {'] + [f' P_{p[0]},' for p in ports] + [' PORT_COUNT };',
 'typedef struct {float def,lo,hi;} PortSpec;',
 'static const PortSpec specs[PORT_COUNT] = {'] + [f' {{ {d:.6f}f, {lo:.6f}f, {hi:.6f}f }},' for _,_,_,d,lo,hi,_ in ports]+['};','#endif']
(src/'ports.h').write_text('\n'.join(header)+'\n')
prefixes='''@prefix lv2: <http://lv2plug.in/ns/lv2core#> .
@prefix doap: <http://usefulinc.com/ns/doap#> .
@prefix ui: <http://lv2plug.in/ns/extensions/ui#> .
@prefix state: <http://lv2plug.in/ns/ext/state#> .
@prefix urid: <http://lv2plug.in/ns/ext/urid#> .
@prefix pp: <http://lv2plug.in/ns/ext/port-props#> .
@prefix units: <http://lv2plug.in/ns/extensions/units#> .
@prefix rdf: <http://www.w3.org/1999/02/22-rdf-syntax-ns#> .
@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .
'''
(bundle/'manifest.ttl').write_text(prefixes+f'''
<{uri}> a lv2:Plugin ;
    lv2:binary <processor.so> ;
    rdfs:seeAlso <plugin.ttl> .
<{uri}#ui> a ui:X11UI ;
    ui:binary <editor.so> ;
    rdfs:seeAlso <plugin.ttl> .
''')
ps=[]
for idx,(ident,sym,label,d,lo,hi,flags) in enumerate(ports):
 kind='AudioPort' if 'audio' in flags else 'ControlPort'
 direction='OutputPort' if flags in ('audio-out','latency') else 'InputPort'
 props=[f'a lv2:{kind}, lv2:{direction}',f'lv2:index {idx}',f'lv2:symbol "{sym}"',f'lv2:name "{label}"']
 if kind=='ControlPort':
  if flags!='latency': props += [f'lv2:default {d}',f'lv2:minimum {lo}',f'lv2:maximum {hi}']
  if 'toggle' in flags: props += ['lv2:portProperty lv2:toggled']
  if 'manual' in flags: props += ['lv2:portProperty pp:notAutomatic']
  if flags=='mode':
   props+=['lv2:portProperty lv2:integer, lv2:enumeration',
    'lv2:scalePoint '+', '.join(f'[ rdfs:label "{n}" ; rdf:value {i} ]' for i,n in enumerate(['Off','Gate','Compress']))]
  if 'fft' in flags:
   props+=['lv2:portProperty lv2:integer, lv2:enumeration, lv2:connectionOptional',
    'lv2:scalePoint '+', '.join(f'[ rdfs:label "{n}" ; rdf:value {n} ]' for n in (256,512,1024,2048,4096,8192))]
  if flags=='latency': props+=['lv2:designation lv2:latency','lv2:portProperty lv2:reportsLatency, lv2:integer','units:unit units:frame']
  elif flags in ('db','ms','pct'):props+=[f'units:unit units:{flags}']
 ps.append('[ '+' ; '.join(props)+' ]')
(bundle/'plugin.ttl').write_text(prefixes+f'''
<{uri}> a lv2:Plugin, lv2:SpectralPlugin ;
    doap:name "{name}" ;
    doap:license <https://www.gnu.org/licenses/gpl-3.0.html> ;
    lv2:minorVersion 2 ; lv2:microVersion 0 ;
    lv2:optionalFeature lv2:hardRTCapable, urid:map ;
    lv2:extensionData state:interface ;
    ui:ui <{uri}#ui> ;
    lv2:port '''+',\n    '.join(ps)+f''' .
<{uri}#ui> a ui:X11UI ;
    lv2:requiredFeature ui:parent, ui:idleInterface, <http://lv2plug.in/ns/ext/instance-access> ;
    lv2:optionalFeature ui:resize, ui:fixedSize, ui:noUserResize, ui:touch ;
    lv2:extensionData ui:idleInterface .
''')
print(bundle)
