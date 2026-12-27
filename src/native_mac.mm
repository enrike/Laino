/* SPDX-License-Identifier: GPL-3.0-or-later
 * Native Cocoa NSView frontend, using the system font and Retina-aware
 * AppKit drawing. The shared editor supplies every control and coordinate.
 */
#import <Cocoa/Cocoa.h>
#include "native_ui.h"
#include <chrono>
#include <memory>

@class LainoNativeView04;
struct Native {
 LainoNativeView04 *view=nil;
 NSTimer *timer=nil;
 NSImage *logo=nil;
 void *context=nullptr;
 NativeCallbacks callbacks{};
 int width=1024,height=670;
 double wheel=0;
};
struct Canvas {Native& view;};
static NSColor* color(unsigned rgb){
 return [NSColor colorWithSRGBRed:((rgb>>16)&255)/255.0 green:((rgb>>8)&255)/255.0 blue:(rgb&255)/255.0 alpha:1];
}
@interface LainoNativeView04 : NSView {
 Native *native;
 NSTrackingArea *tracking;
}
- (id)initWithFrame:(NSRect)frame native:(Native *)engine;
- (void)detachNative;
- (void)tick:(NSTimer *)timer;
@end
@implementation LainoNativeView04
- (id)initWithFrame:(NSRect)frame native:(Native *)engine {
 self=[super initWithFrame:frame];if(self){native=engine;tracking=nil;}return self;
}
- (BOOL)isFlipped{return YES;}
- (BOOL)isOpaque{return YES;}
- (BOOL)acceptsFirstResponder{return YES;}
- (BOOL)acceptsFirstMouse:(NSEvent *)event{(void)event;return YES;}
- (void)updateTrackingAreas {
 [super updateTrackingAreas];
 if(tracking){[self removeTrackingArea:tracking];[tracking release];}
 tracking=[[NSTrackingArea alloc] initWithRect:NSZeroRect
  options:NSTrackingMouseEnteredAndExited|NSTrackingMouseMoved|NSTrackingActiveAlways|NSTrackingInVisibleRect
  owner:self userInfo:nil];
 [self addTrackingArea:tracking];
}
- (void)dealloc {
 if(tracking){[self removeTrackingArea:tracking];[tracking release];}
 [super dealloc];
}
- (void)detachNative{native=nullptr;}
- (void)drawRect:(NSRect)dirty {
 (void)dirty;
 if(!native)return;
 NSRect bounds=[self bounds];if(bounds.size.width<=0||bounds.size.height<=0)return;
 [NSGraphicsContext saveGraphicsState];
 NSAffineTransform *transform=[NSAffineTransform transform];
 [transform scaleXBy:bounds.size.width/native->width yBy:bounds.size.height/native->height];
 [transform concat];
 Canvas canvas{*native};native->callbacks.paint(native->context,&canvas);
 [NSGraphicsContext restoreGraphicsState];
}
- (void)tick:(NSTimer *)timer {
 (void)timer;if(native)native->callbacks.tick(native->context);
}
- (NSPoint)logicalPoint:(NSEvent *)event {
 NSPoint p=[self convertPoint:[event locationInWindow] fromView:nil];
 NSRect bounds=[self bounds];if(native&&bounds.size.width>0&&bounds.size.height>0){
  p.x*=native->width/bounds.size.width;p.y*=native->height/bounds.size.height;
 }return p;
}
- (void)pointer:(NSEvent *)event type:(int)type button:(unsigned)button {
 if(!native)return;NSPoint p=[self logicalPoint:event];
 native->callbacks.pointer(native->context,type,(int)p.x,(int)p.y,button);
}
- (void)mouseDown:(NSEvent *)event {
 [[self window] makeFirstResponder:self];
 if([event modifierFlags]&NSEventModifierFlagControl)[self pointer:event type:4 button:3];
 else [self pointer:event type:4 button:1];
}
- (void)rightMouseDown:(NSEvent *)event{[[self window] makeFirstResponder:self];[self pointer:event type:4 button:3];}
- (void)mouseUp:(NSEvent *)event{[self pointer:event type:5 button:1];}
- (void)mouseMoved:(NSEvent *)event{[self pointer:event type:6 button:0];}
- (void)mouseDragged:(NSEvent *)event{[self pointer:event type:6 button:0];}
- (void)mouseExited:(NSEvent *)event{(void)event;if(native)native->callbacks.leave(native->context);}
- (void)scrollWheel:(NSEvent *)event {
 if(!native)return;
 double delta=[event scrollingDeltaY];if(!delta)return;
 if([event hasPreciseScrollingDeltas]){
  native->wheel+=delta/8.0;
  while(native->wheel>=1){[self pointer:event type:4 button:4];native->wheel-=1;}
  while(native->wheel<=-1){[self pointer:event type:4 button:5];native->wheel+=1;}
 }else [self pointer:event type:4 button:delta>0?4:5];
}
- (BOOL)resignFirstResponder {
 if(native){native->callbacks.pointer(native->context,5,0,0,1);native->callbacks.leave(native->context);}
 return [super resignFirstResponder];
}
- (void)keyDown:(NSEvent *)event {
 if(!native)return;
 unsigned long k=0;
 switch([event keyCode]){
  case 53:k=0xff1b;break;case 115:k=0xff50;break;case 51:k=0xff08;break;
  case 123:k=0xff51;break;case 126:k=0xff52;break;case 124:k=0xff53;break;case 125:k=0xff54;break;
  default:[super keyDown:event];return;
 }
 native->callbacks.key(native->context,k);
}
@end

extern "C" void* laino_native_open(void* parent,void* context,const NativeCallbacks* callbacks,int w,int h,const unsigned char* logo,size_t size){
 if(!parent||!context||!callbacks||![NSThread isMainThread]||w<=0||h<=0)return nullptr;
 @autoreleasepool {
  auto n=std::make_unique<Native>();n->context=context;n->callbacks=*callbacks;n->width=w;n->height=h;
  NSData *data=[NSData dataWithBytes:logo length:size];n->logo=[[NSImage alloc] initWithData:data];
  if(!n->logo)return nullptr;
  n->view=[[LainoNativeView04 alloc] initWithFrame:NSMakeRect(0,0,w,h) native:n.get()];
  if(!n->view){[n->logo release];return nullptr;}
  [(NSView*)parent addSubview:n->view];
  n->timer=[[NSTimer timerWithTimeInterval:.03 target:n->view selector:@selector(tick:) userInfo:nil repeats:YES] retain];
  [[NSRunLoop mainRunLoop] addTimer:n->timer forMode:NSRunLoopCommonModes];
  [n->view setNeedsDisplay:YES];
  return n.release();
 }
}
extern "C" void laino_native_close(void* v){
 if(!v)return;
 @autoreleasepool {
  std::unique_ptr<Native> n(static_cast<Native*>(v));
  [n->timer invalidate];[n->timer release];
  [n->view detachNative];[n->view removeFromSuperview];[n->view release];
  [n->logo release];
 }
}
extern "C" void* laino_native_widget(void* v){return v?(void*)static_cast<Native*>(v)->view:nullptr;}
extern "C" void laino_native_invalidate(void* v){if(v)[static_cast<Native*>(v)->view setNeedsDisplay:YES];}
extern "C" int laino_native_visible(void* v){
 if(!v)return 0;
 auto* n=static_cast<Native*>(v);
 NSWindow* w=[n->view window];
 return w&&[w isVisible]&&![w isMiniaturized]&&![n->view isHiddenOrHasHiddenAncestor];
}
extern "C" uint64_t laino_native_millis(void){
 return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
extern "C" void laino_canvas_rect(NativeCanvas c,double x,double y,double w,double h,unsigned rgb){
 (void)c;[color(rgb) setFill];NSRectFill(NSMakeRect(x,y,w,h));
}
extern "C" void laino_canvas_line(NativeCanvas c,double x,double y,double x2,double y2,unsigned rgb,double width){
 (void)c;[color(rgb) setStroke];NSBezierPath *path=[NSBezierPath bezierPath];[path setLineWidth:width];
 [path moveToPoint:NSMakePoint(x,y)];[path lineToPoint:NSMakePoint(x2,y2)];[path stroke];
}
extern "C" void laino_canvas_text(NativeCanvas c,int x,int y,int size,int bold,unsigned rgb,const char* s,int alignment){
 (void)c;NSString *string=[NSString stringWithUTF8String:s];if(!string)return;
 NSFont *font=bold?[NSFont boldSystemFontOfSize:size]:[NSFont systemFontOfSize:size];
 NSDictionary *attrs=@{NSFontAttributeName:font,NSForegroundColorAttributeName:color(rgb)};
 CGFloat width=[string sizeWithAttributes:attrs].width;
 [string drawAtPoint:NSMakePoint(x-width*alignment*.5,y-[font ascender]) withAttributes:attrs];
}
extern "C" void laino_canvas_logo(NativeCanvas c,int x,int y){
 auto& n=static_cast<Canvas*>(c)->view;
 [n.logo drawInRect:NSMakeRect(x,y,44,28) fromRect:NSZeroRect operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
}
