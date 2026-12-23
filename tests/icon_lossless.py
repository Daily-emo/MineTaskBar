"""Build-time lossless PNG re-filtering. No original user ICO is mutated."""
import struct,zlib,sys,pathlib,math,collections
def paeth(a,b,c):
 p=a+b-c;aa=abs(p-a);bb=abs(p-b);cc=abs(p-c);return a if aa<=bb and aa<=cc else b if bb<=cc else c
def chunk(kind,data):return struct.pack('>I',len(data))+kind+data+struct.pack('>I',zlib.crc32(kind+data)&0xffffffff)
def rgba_png(raw):
 cur=8;ids=[];ih=None
 while cur<len(raw):
  n,k=struct.unpack_from('>I4s',raw,cur);x=raw[cur+8:cur+8+n];cur+=12+n
  if k==b'IHDR':ih=x
  elif k==b'IDAT':ids.append(x)
  elif k!=b'IEND':raise ValueError('unexpected PNG metadata; keep original PNG')
 w,h,d,c,_,_,interlace=struct.unpack('>IIBBBBB',ih);assert (d,c,interlace)==(8,6,0)
 data=zlib.decompress(b''.join(ids));n=w*4;prev=bytes(n);rows=[];assert len(data)==(n+1)*h
 for y in range(h):
  i=(n+1)*y;mode=data[i];row=bytearray(data[i+1:i+1+n])
  for j in range(n):
   a=row[j-4] if j>=4 else 0;b=prev[j];c=prev[j-4] if j>=4 else 0
   f=(0,a,b,(a+b)//2,paeth(a,b,c))[mode];row[j]=(row[j]+f)&255
  rows.append(bytes(row));prev=row
 return w,h,rows
def encode(w,h,rows):
 assert len(rows)==h;dictionary=b"";variants=[bytearray() for _ in range(8)];prev=bytes(w*4);signed=bytes(min(i,256-i) for i in range(256))
 for row in rows:
  left=b'\0'*4+row[:-4];upperleft=b'\0'*4+prev[:-4]
  choices=[row,bytes((n-a)&255 for n,a in zip(row,left)),bytes((n-b)&255 for n,b in zip(row,prev)),bytes((n-(a+b)//2)&255 for n,a,b in zip(row,left,prev)),bytes((n-paeth(a,b,c))&255 for n,a,b,c in zip(row,left,prev,upperleft))]
  for j,filtered in enumerate(choices):variants[j].extend(bytes([j])+filtered)
  best=min(range(5),key=lambda i:sum(choices[i].translate(signed)));variants[5].extend(bytes([best])+choices[best])
  # Try two more reversible per-row PNG filters. Do not quantize or alter any RGBA pixel.
  tagged=[bytes([j])+v for j,v in enumerate(choices)]
  def deflate_cost(j):
   z=zlib.compressobj(3,zdict=dictionary or b'\\0');return len(z.compress(tagged[j])+z.flush())
  best=min(range(5),key=deflate_cost);variants[6].extend(tagged[best]);dictionary=(dictionary+tagged[best])[-8192:]
  best=min(range(5),key=lambda j:-sum(v*math.log2(v/len(row)) for v in collections.Counter(choices[j]).values()))
  variants[7].extend(tagged[best]);prev=row
 def compress(v,mem,strategy):
  z=zlib.compressobj(9,zlib.DEFLATED,15,mem,strategy);return z.compress(v)+z.flush()
 body=min((compress(v,m,s) for v in variants for m in (8,9) for s in (zlib.Z_DEFAULT_STRATEGY,zlib.Z_FILTERED)),key=len);return b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',w,h,8,6,0,0,0))+chunk(b'IDAT',body)+chunk(b'IEND',b'')
def pixels(x):
 if x[:8]==b'\x89PNG\r\n\x1a\n':return rgba_png(x)
 hdr,w,h,planes,bit,comp=struct.unpack_from('<IiiHHI',x)
 if (hdr,planes,bit,comp)!=(40,1,32,0):return None
 h//=2;stride=w*4;mstride=((w+31)//32)*4;assert len(x)==40+stride*h+mstride*h
 out=[];opaque=any(x[40+3:40+stride*h:4]);assert opaque
 for y in range(h-1,-1,-1):
  a=40+y*stride;row=x[a:a+stride];mask=40+h*stride+y*mstride
  # Do not alter contradictory AND/XOR semantics. Keep that entire frame unchanged.
  if any(bool(x[mask+(j>>3)]&(128>>(j&7)))!=(row[4*j+3]==0)for j in range(w)):return None
  out.append(b''.join(bytes((r,g,b,a))for b,g,r,a in struct.iter_unpack('BBBB',row)))
 return w,h,out
def tighter_png(block):
 # Release build dependency only: zopfli==0.2.3.post1. A portable local install:
 # python -m pip install --no-cache-dir --target qa/icon-size/zopfli-deps zopfli==0.2.3.post1
 # No runtime dependency or change to icon format. Leave IHDR and all RGBA values intact.
 try:
  from zopfli.zlib import compress
 except ImportError:
  local=pathlib.Path(__file__).resolve().parents[1]/'qa'/'icon-size'/'zopfli-deps'
  sys.path.insert(0,str(local))
  from zopfli.zlib import compress
 off=8;out=bytearray(block[:8]);ids=bytearray()
 while off<len(block):
  n,k=struct.unpack_from('>I4s',block,off);v=block[off+8:off+8+n];off+=n+12
  if k==b'IDAT':ids.extend(v);continue
  if k==b'IEND':
   raw=zlib.decompress(ids);opt=compress(raw,numiterations=15)
   assert zlib.decompress(opt)==raw
   out.extend(chunk(b'IDAT',min((bytes(ids),opt),key=len)))
  out.extend(chunk(k,v))
 return bytes(out)
def repack(src,dst):
 b=src.read_bytes();n=struct.unpack_from('<H',b,4)[0];table=bytearray(b[:6+16*n]);buf=bytearray()
 for i in range(n):
  len_,pos=struct.unpack_from('<II',table,6+16*i+8);old=b[pos:pos+len_];new=old;pix=pixels(old)
  if pix:
   block=tighter_png(encode(*pix))
   if len(block)<len(old) and rgba_png(block)==pix:new=block
  struct.pack_into('<II',table,6+16*i+8,len(new),len(table)+len(buf));buf.extend(new);print(i,len(old),'->',len(new))
 dst.write_bytes(table+buf);print('ICO',len(b),'->',len(table+buf))
if __name__=='__main__':repack(pathlib.Path(sys.argv[1]),pathlib.Path(sys.argv[2]))
