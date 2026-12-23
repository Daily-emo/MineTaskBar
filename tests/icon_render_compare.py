"""Compare actual Windows rendered icon pixels, on both black and white backgrounds."""
import ctypes as c,struct
P=c.c_void_p;U=c.c_uint;I=c.c_int;D=c.c_ulong
u=c.WinDLL('user32',use_last_error=True);g=c.WinDLL('gdi32',use_last_error=True)
def func(d,name,r,*args):
 f=getattr(d,name);f.restype=r;f.argtypes=args;return f
icon=func(u,'CreateIconFromResourceEx',P,P,D,I,D,I,I,U);drop=func(u,'DestroyIcon',I,P);draw=func(u,'DrawIconEx',I,P,I,I,P,I,I,U,P,U)
dc=func(g,'CreateCompatibleDC',P,P);free=func(g,'DeleteDC',I,P);dib=func(g,'CreateDIBSection',P,P,P,U,c.POINTER(P),P,D);select=func(g,'SelectObject',P,P,P);delete=func(g,'DeleteObject',I,P);flush=func(g,'GdiFlush',I)
def draw_frame(frame,w,h,bg):
 hi=icon(frame,len(frame),1,0x30000,w,h,0);assert hi
 hd=dc(None);assert hd
 hdr=struct.pack('<IiiHHIIIIII',40,w,-h,1,32,0,w*h*4,0,0,0,0)
 ptr=P();bmp=dib(hd,hdr,0,c.byref(ptr),None,0);assert bmp
 old=select(hd,bmp)
 try:
  c.memset(ptr,bg,w*h*4);assert draw(hd,0,0,hi,w,h,0,None,3);flush();return c.string_at(ptr,w*h*4)
 finally: select(hd,old);delete(bmp);free(hd);drop(hi)
