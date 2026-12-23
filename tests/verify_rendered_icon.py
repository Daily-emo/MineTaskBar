"""Read a built Windows EXE's grouped icon resources as plain data; never load it as code."""
from pathlib import Path
import argparse,ctypes as c,struct,json,hashlib
from icon_lossless import pixels
from icon_render_compare import draw_frame
p=argparse.ArgumentParser();p.add_argument('exe',type=Path);a=p.parse_args()
root=Path(__file__).resolve().parents[1];ico=(root/'resources/icon.ico').read_bytes()
k=c.WinDLL('kernel32',use_last_error=True);PTR=c.c_void_p
def fn(name,rest,*args):f=getattr(k,name);f.restype=rest;f.argtypes=args;return f
load=fn('LoadLibraryExW',PTR,c.c_wchar_p,PTR,c.c_uint32)
find=fn('FindResourceW',PTR,PTR,PTR,PTR);size=fn('SizeofResource',c.c_uint32,PTR,PTR)
get=fn('LoadResource',PTR,PTR,PTR);lock=fn('LockResource',PTR,PTR);free=fn('FreeLibrary',c.c_int,PTR)
h=load(str(a.exe.resolve()),None,0x22);assert h,c.get_last_error() # AS_IMAGE_RESOURCE | AS_DATAFILE; no executable initialization
def resource(n,t):
 r=find(h,n,t);assert r,(n,t,c.get_last_error());length=size(h,r);data=lock(get(h,r));assert data
 return c.string_at(data,length)
try:
 group=resource(101,14);assert group[:6]==ico[:6];zero,ty,n=struct.unpack_from('<HHH',ico);assert zero==0 and ty==1
 results=[];allbytes=True
 for i in range(n):
  w,hi,colors,res,planes,bit,len1,ofs=struct.unpack_from('<BBBBHHII',ico,6+16*i)
  W,H,C,R,P,B,L,ID=struct.unpack_from('<BBBBHHIH',group,6+14*i)
  assert (W,H,C,R,P,B)==(w,hi,colors,res,planes,bit)
  new=resource(ID,3);orig=ico[ofs:ofs+len1];assert len(new)==L;allbytes &= (new==orig)
  if new!=orig:
   px=pixels(orig);assert px and px==pixels(new),(i,ID)
  for bg in (0,255):assert draw_frame(new,w or 256,hi or 256,bg)==draw_frame(orig,w or 256,hi or 256,bg),('actual Windows pixels differ',i,bg)
  results.append({'pixels':(w or 256,hi or 256),'size':L,'bitDepth':B})
 out={'exe':str(a.exe.resolve()),'icoSHA256':hashlib.sha256(ico).hexdigest(),'allIconImagesByteIdentical':bool(allbytes),'allIconPixelsIdentical':True,'windowsDrawIconExComparisons':n*2,'frames':results}
 print(json.dumps(out,ensure_ascii=False))
finally:free(h)
