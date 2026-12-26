/* SPDX-License-Identifier: GPL-3.0-or-later
 * Minimal LV2 C ABI declarations, compatible with the standard binary interface.
 */
#ifndef SPECTRAL_ABI_H
#define SPECTRAL_ABI_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define LV "http://lv2plug.in/ns/"
#if defined(_WIN32)
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif
typedef void *Handle;
typedef struct {const char *URI; void *data;} Feature;
typedef const Feature *const *Features;
static inline void *feature(Features fs,const char *uri) {
    for (; fs && *fs; ++fs) if (!strcmp((*fs)->URI,uri)) return (*fs)->data;
    return NULL;
}
typedef struct Descriptor Descriptor;
struct Descriptor {
 const char *URI;
 Handle (*instantiate)(const Descriptor*,double,const char*,Features);
 void (*connect_port)(Handle,uint32_t,void*);
 void (*activate)(Handle);
 void (*run)(Handle,uint32_t);
 void (*deactivate)(Handle);
 void (*cleanup)(Handle);
 const void *(*extension_data)(const char*);
};
typedef struct {void *handle; uint32_t (*map)(void*,const char*);} URIDMap;
typedef int (*Store)(void*,uint32_t,const void*,size_t,uint32_t,uint32_t);
typedef const void *(*Retrieve)(void*,uint32_t,size_t*,uint32_t*,uint32_t*);
typedef struct {
 int (*save)(Handle,Store,void*,uint32_t,Features);
 int (*restore)(Handle,Retrieve,void*,uint32_t,Features);
} StateInterface;
typedef void (*UIWrite)(Handle,uint32_t,uint32_t,uint32_t,const void*);
typedef struct UIDescriptor UIDescriptor;
struct UIDescriptor {
 const char *URI;
 Handle (*instantiate)(const UIDescriptor*,const char*,const char*,UIWrite,Handle,Handle*,Features);
 void (*cleanup)(Handle);
 void (*port_event)(Handle,uint32_t,uint32_t,uint32_t,const void*);
 const void *(*extension_data)(const char*);
};
typedef struct {int (*idle)(Handle);} IdleInterface;
typedef struct {Handle handle; int (*ui_resize)(Handle,int,int);} UIResize;
#ifdef __cplusplus
typedef bool LainoBool;
extern "C" {
#else
typedef _Bool LainoBool;
#endif
typedef struct {Handle handle; void (*touch)(Handle,uint32_t,LainoBool);} UITouch;
EXPORT const Descriptor *lv2_descriptor(uint32_t);
EXPORT const UIDescriptor *lv2ui_descriptor(uint32_t);
#if defined(_WIN32) || defined(__APPLE__)
void laino_ui_set_poll(Handle,void (*)(void*),void*);
#endif
/* Shared native engine wrapper API, also used by the VST3 adapter.
 * Reconfigure only with processing inactive; the DSP instance stays at a
 * stable address for the editor and its original profile is preserved. */
EXPORT int laino_set_rate(Handle,double);
EXPORT int laino_validate_profile(const char*,size_t);
#ifdef __cplusplus
}
#endif
#endif
