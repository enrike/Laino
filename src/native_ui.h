/* SPDX-License-Identifier: GPL-3.0-or-later
 * Small native frontend interface. Editor layout/controls stay in editor.c.
 * Win32/GDI+ and Cocoa use platform drawing, timers and child view embedding.
 */
#ifndef LAINO_NATIVE_UI_H
#define LAINO_NATIVE_UI_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef void *NativeCanvas;
typedef struct {
 void (*paint)(void *context,NativeCanvas canvas);
 /* Event types use the shared editor's press=4, release=5, move=6. */
 void (*pointer)(void *context,int type,int x,int y,unsigned button);
 void (*key)(void *context,unsigned long keysym);
 void (*leave)(void *context);
 void (*tick)(void *context);
} NativeCallbacks;
void *laino_native_open(void *parent,void *context,const NativeCallbacks *,
                       int width,int height,const unsigned char *logo,size_t logo_size);
void laino_native_close(void *view);
void *laino_native_widget(void *view);
void laino_native_invalidate(void *view);
int laino_native_visible(void *view);
uint64_t laino_native_millis(void);
void laino_canvas_rect(NativeCanvas,double x,double y,double w,double h,unsigned color);
void laino_canvas_line(NativeCanvas,double x,double y,double x2,double y2,unsigned color,double width);
void laino_canvas_text(NativeCanvas,int x,int y,int size,int bold,unsigned color,const char *s,int alignment);
void laino_canvas_logo(NativeCanvas,int x,int y);
#ifdef __cplusplus
}
#endif
#endif
