/* SPDX-License-Identifier: GPL-3.0-or-later
 * Native Win32 child editor, with GDI+ drawing and a per-window UI timer.
 * No global DLL search path changes or third-party DLLs.
 */
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>
#include "native_ui.h"
#include <memory>
#include <mutex>
#include <string>
#include <cstring>

namespace {
using namespace Gdiplus;
constexpr wchar_t windowClass[]=L"ixi.audio.Laino.NativeView.04";
constexpr UINT_PTR timerId=1;
struct Native {
 HWND window=nullptr;
 int width=1024,height=670;
 void *context=nullptr;
 NativeCallbacks callbacks{};
 ULONG_PTR gdiplus=0;
 IStream *stream=nullptr;
 std::unique_ptr<Image> logo;
 std::unique_ptr<Bitmap> buffer;
 int bw=0,bh=0;
 int wheel=0;
 bool dragging=false,registered=false;
 ~Native(){
  buffer.reset();logo.reset();
  if(stream)stream->Release();
  if(gdiplus)GdiplusShutdown(gdiplus);
 }
};
struct Canvas {Graphics& graphics;Native& view;};
std::mutex classMutex;
HINSTANCE module=nullptr;
unsigned users=0;
LRESULT CALLBACK wndproc(HWND,UINT,WPARAM,LPARAM);
bool registerView(Native& n){
 std::lock_guard<std::mutex> lock(classMutex);
 if(!users){
  if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
      reinterpret_cast<LPCWSTR>(&wndproc),&module))return false;
  WNDCLASSEXW c{};c.cbSize=sizeof c;c.hInstance=module;c.lpszClassName=windowClass;
  c.lpfnWndProc=wndproc;c.hCursor=LoadCursorW(nullptr,IDC_ARROW);
  if(!RegisterClassExW(&c))return false;
 }
 ++users;n.registered=true;return true;
}
void unregisterView(Native& n){
 if(!n.registered)return;
 std::lock_guard<std::mutex> lock(classMutex);
 if(--users==0){UnregisterClassW(windowClass,module);module=nullptr;}
 n.registered=false;
}
bool loadLogo(Native& n,const unsigned char* bytes,size_t size){
 HGLOBAL mem=GlobalAlloc(GMEM_MOVEABLE,size);if(!mem)return false;
 void* data=GlobalLock(mem);if(!data){GlobalFree(mem);return false;}
 std::memcpy(data,bytes,size);GlobalUnlock(mem);
 if(CreateStreamOnHGlobal(mem,TRUE,&n.stream)!=S_OK){GlobalFree(mem);return false;}
 n.logo.reset(Image::FromStream(n.stream,FALSE));
 return n.logo&&n.logo->GetLastStatus()==Ok;
}
Color color(unsigned rgb){return Color(255,static_cast<BYTE>(rgb>>16),static_cast<BYTE>(rgb>>8),static_cast<BYTE>(rgb));}
void client(Native& n,int& w,int& h){RECT r{};GetClientRect(n.window,&r);w=r.right-r.left;h=r.bottom-r.top;}
void pointer(Native& n,int type,int x,int y,unsigned button){
 int w,h;client(n,w,h);
 if(w>0&&h>0)n.callbacks.pointer(n.context,type,x*n.width/w,y*n.height/h,button);
}
void release(Native& n,int x,int y){
 if(n.dragging){n.dragging=false;pointer(n,5,x,y,1);}
 if(GetCapture()==n.window)ReleaseCapture();
}
unsigned long keySymbol(WPARAM k){
 switch(k){case VK_ESCAPE:return 0xff1b;case VK_HOME:return 0xff50;case VK_BACK:return 0xff08;
 case VK_LEFT:return 0xff51;case VK_UP:return 0xff52;case VK_RIGHT:return 0xff53;case VK_DOWN:return 0xff54;default:return 0;}
}
void render(Native& n,HDC dc){
 int w,h;client(n,w,h);if(w<1||h<1)return;
 if(!n.buffer||n.bw!=w||n.bh!=h){
  n.buffer.reset(new Bitmap(w,h,PixelFormat32bppPARGB));n.bw=w;n.bh=h;
 }
 if(!n.buffer||n.buffer->GetLastStatus()!=Ok)return;
 {
  Graphics graphics(n.buffer.get());
  graphics.SetSmoothingMode(SmoothingModeAntiAlias);
  graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
  graphics.ScaleTransform(REAL(w)/n.width,REAL(h)/n.height);
  Canvas canvas{graphics,n};n.callbacks.paint(n.context,&canvas);
 }
 Graphics target(dc);target.DrawImage(n.buffer.get(),0,0,w,h);
}
LRESULT CALLBACK wndproc(HWND window,UINT message,WPARAM wp,LPARAM lp){
 Native* n=reinterpret_cast<Native*>(GetWindowLongPtrW(window,GWLP_USERDATA));
 if(message==WM_NCCREATE){
  n=static_cast<Native*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
  n->window=window;SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(n));
 }
 if(!n)return DefWindowProcW(window,message,wp,lp);
 switch(message){
  case WM_ERASEBKGND:return 1;
  case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(window,&ps);if(dc)render(*n,dc);EndPaint(window,&ps);return 0;}
  case WM_SIZE:InvalidateRect(window,nullptr,FALSE);return 0;
  case WM_TIMER:if(wp==timerId){n->callbacks.tick(n->context);return 0;}break;
  case WM_LBUTTONDOWN:
   SetFocus(window);n->dragging=true;SetCapture(window);
   pointer(*n,4,GET_X_LPARAM(lp),GET_Y_LPARAM(lp),1);break;
  case WM_RBUTTONDOWN:
   SetFocus(window);pointer(*n,4,GET_X_LPARAM(lp),GET_Y_LPARAM(lp),3);break;
  case WM_LBUTTONUP:release(*n,GET_X_LPARAM(lp),GET_Y_LPARAM(lp));break;
  case WM_CAPTURECHANGED:case WM_CANCELMODE:release(*n,0,0);break;
  case WM_MOUSEMOVE:{
   TRACKMOUSEEVENT t{sizeof t,TME_LEAVE,window,0};TrackMouseEvent(&t);
   pointer(*n,6,GET_X_LPARAM(lp),GET_Y_LPARAM(lp),0);break;}
  case WM_MOUSELEAVE:n->callbacks.leave(n->context);break;
  case WM_MOUSEWHEEL:{
   POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};ScreenToClient(window,&p);
   n->wheel+=GET_WHEEL_DELTA_WPARAM(wp);
   while(n->wheel>=WHEEL_DELTA){pointer(*n,4,p.x,p.y,4);n->wheel-=WHEEL_DELTA;}
   while(n->wheel<=-WHEEL_DELTA){pointer(*n,4,p.x,p.y,5);n->wheel+=WHEEL_DELTA;}break;}
  case WM_GETDLGCODE:return DLGC_WANTARROWS|DLGC_WANTCHARS;
  case WM_KEYDOWN:{auto k=keySymbol(wp);if(!k)return DefWindowProcW(window,message,wp,lp);n->callbacks.key(n->context,k);break;}
  case WM_KILLFOCUS:release(*n,0,0);n->callbacks.leave(n->context);break;
  case WM_DESTROY:KillTimer(window,timerId);release(*n,0,0);return 0;
  case WM_NCDESTROY:SetWindowLongPtrW(window,GWLP_USERDATA,0);n->window=nullptr;return DefWindowProcW(window,message,wp,lp);
  default:return DefWindowProcW(window,message,wp,lp);
 }
 return 0;
}
std::wstring wide(const char* s){
 int n=MultiByteToWideChar(CP_UTF8,0,s,-1,nullptr,0);
 if(n<1)return {};
 std::wstring out(static_cast<size_t>(n),L'\0');MultiByteToWideChar(CP_UTF8,0,s,-1,out.data(),n);
 out.resize(static_cast<size_t>(n-1));return out;
}
} // namespace

extern "C" void* laino_native_open(void* parent,void* context,const NativeCallbacks* cb,int w,int h,const unsigned char* logo,size_t size){
 if(!parent||!IsWindow(static_cast<HWND>(parent))||!context||!cb||w<=0||h<=0)return nullptr;
 auto n=std::make_unique<Native>();n->context=context;n->callbacks=*cb;n->width=w;n->height=h;
 GdiplusStartupInput input;
 if(GdiplusStartup(&n->gdiplus,&input,nullptr)!=Ok){n->gdiplus=0;return nullptr;}
 if(!loadLogo(*n,logo,size)||!registerView(*n))return nullptr;
 HWND window=CreateWindowExW(0,windowClass,L"Laino",WS_CHILD|WS_CLIPSIBLINGS|WS_VISIBLE,
     0,0,w,h,static_cast<HWND>(parent),nullptr,module,n.get());
 if(!window){unregisterView(*n);return nullptr;}
 if(!SetTimer(window,timerId,30,nullptr)){DestroyWindow(window);unregisterView(*n);return nullptr;}
 return n.release();
}
extern "C" void laino_native_close(void* v){
 if(!v)return;std::unique_ptr<Native> n(static_cast<Native*>(v));
 if(n->window){KillTimer(n->window,timerId);DestroyWindow(n->window);}
 unregisterView(*n);
}
extern "C" void* laino_native_widget(void* v){return v?static_cast<Native*>(v)->window:nullptr;}
extern "C" void laino_native_invalidate(void* v){auto* n=static_cast<Native*>(v);if(n&&n->window)InvalidateRect(n->window,nullptr,FALSE);}
extern "C" int laino_native_visible(void* v){
 HWND w=v?static_cast<Native*>(v)->window:nullptr;
 return w&&IsWindowVisible(w)&&!IsIconic(GetAncestor(w,GA_ROOT));
}
extern "C" uint64_t laino_native_millis(void){return GetTickCount64();}
extern "C" void laino_canvas_rect(NativeCanvas c,double x,double y,double w,double h,unsigned rgb){
 auto& g=static_cast<Canvas*>(c)->graphics;SolidBrush brush(color(rgb));g.FillRectangle(&brush,REAL(x),REAL(y),REAL(w),REAL(h));
}
extern "C" void laino_canvas_line(NativeCanvas c,double x,double y,double x2,double y2,unsigned rgb,double width){
 auto& g=static_cast<Canvas*>(c)->graphics;Pen pen(color(rgb),REAL(width));g.DrawLine(&pen,REAL(x),REAL(y),REAL(x2),REAL(y2));
}
extern "C" void laino_canvas_text(NativeCanvas c,int x,int y,int size,int bold,unsigned rgb,const char* s,int alignment){
 auto& g=static_cast<Canvas*>(c)->graphics;auto ws=wide(s);if(ws.empty())return;
 FontFamily preferred(L"Segoe UI");
 const FontFamily* family=preferred.GetLastStatus()==Ok?&preferred:FontFamily::GenericSansSerif();
 int style=bold?FontStyleBold:FontStyleRegular;
 Font font(family,REAL(size),style,UnitPixel);
 StringFormat format(StringFormat::GenericTypographic());
 format.SetFormatFlags(format.GetFormatFlags()|StringFormatFlagsNoClip|StringFormatFlagsMeasureTrailingSpaces);
 RectF bounds;g.MeasureString(ws.c_str(),-1,&font,PointF(0,0),&format,&bounds);
 float advance=bounds.Width;
 float ascent=REAL(size)*family->GetCellAscent(style)/family->GetEmHeight(style);
 SolidBrush brush(color(rgb));
 g.DrawString(ws.c_str(),-1,&font,PointF(REAL(x)-advance*(alignment*.5f),REAL(y)-ascent),&format,&brush);
}
extern "C" void laino_canvas_logo(NativeCanvas c,int x,int y){
 auto& canvas=*static_cast<Canvas*>(c);if(canvas.view.logo)canvas.graphics.DrawImage(canvas.view.logo.get(),x,y,44,28);
}
