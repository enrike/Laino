#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check discovery, metadata, actual Lilv instantiation, and UI entry point."""
import ctypes as C
from pathlib import Path
import numpy as np
root=Path(__file__).resolve().parents[1]
name=(root/'NAME').read_text().strip()
bundle=root/(name+'.lv2')
base=f"urn:{name.lower().replace(' ','-')}:spectral:1"
P=C.c_void_p; U=C.c_uint32; F=C.c_float; S=C.c_char_p
lib=C.CDLL('liblilv-0.so.0')
def call(n,r,types,*args):
 fn=getattr(lib,'lilv_'+n);fn.restype=r;fn.argtypes=types
 return fn(*args)
w=call('world_new',P,[])
assert w
def uri(s):return call('new_uri',P,[P,S],w,s.encode())
bundle_uri=uri(bundle.as_uri()+'/')
call('world_load_bundle',None,[P,P],w,bundle_uri)
all_plugins=call('world_get_all_plugins',P,[P],w)
node=uri(base)
plugin=call('plugins_get_by_uri',P,[P,P],all_plugins,node)
assert plugin and call('plugin_verify',C.c_bool,[P],plugin)
ports=call('plugin_get_num_ports',U,[P],plugin)
assert ports==38,ports
assert call('plugin_has_latency',C.c_bool,[P],plugin)
lat=call('plugin_get_latency_port_index',U,[P],plugin)
assert lat==36
uis=call('plugin_get_uis',P,[P],plugin)
assert call('uis_size',C.c_size_t,[P],uis)==1
# Lilv exposes these first fields for its inline run/connect functions.
class Instance(C.Structure):_fields_=[('desc',C.POINTER(P)),('handle',P),('pimpl',P)]
ptr=call('plugin_instantiate',P,[P,C.c_double,P],plugin,48000,None)
assert ptr
inst=C.cast(ptr,C.POINTER(Instance)).contents
def method(i,*types):return C.CFUNCTYPE(None,P,*types)(inst.desc[i])
connect=method(2,U,P);run=method(4,U)
ctrl=[F(0) for _ in range(ports-4)]
ctrl[2].value=24;ctrl[3].value=3;ctrl[4].value=100
ctrl[6].value=-45;ctrl[7].value=3;ctrl[8].value=24;ctrl[10].value=100;ctrl[37-4].value=4096
for i,v in enumerate(ctrl):connect(inst.handle,i+4,C.cast(C.byref(v),P))
method(3)(inst.handle)
x=np.random.default_rng(42).normal(0,.1,(2,16384)).astype('float32')
y=np.zeros_like(x)
for i in range(0,x.shape[1],311):
 for c in range(2):
  connect(inst.handle,c,x[c,i:].ctypes.data)
  connect(inst.handle,2+c,y[c,i:].ctypes.data)
 run(inst.handle,min(311,x.shape[1]-i))
assert ctrl[36-4].value==4096
assert np.max(np.abs(y[:,4096:]-x[:,:-4096]))<2e-6
method(5)(inst.handle);call('instance_free',None,[P],ptr)
call('uis_free',None,[P],uis)
for n in (bundle_uri,node):call('node_free',None,[P],n)
call('world_free',None,[P],w)
ui=C.CDLL(str(bundle/'editor.so'))
class UIHead(C.Structure):_fields_=[('uri',S),('instantiate',P),('cleanup',P),('event',P),('extra',P)]
ui.lv2ui_descriptor.argtypes=[U];ui.lv2ui_descriptor.restype=C.POINTER(UIHead)
ud=ui.lv2ui_descriptor(0)
assert ud.contents.uri.decode()==base+'#ui'
assert not ui.lv2ui_descriptor(1)
extension=C.CFUNCTYPE(P,S)(ud.contents.extra)
assert extension(b'http://lv2plug.in/ns/extensions/ui#idleInterface')
print(f'Lilv discovery: {ports} ports, latency designation, UI metadata and entry point verified')
print('Lilv instantiation and processing: OK')
