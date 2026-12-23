"""Validate the actual x64 GUI image and its embedded resources without executing it."""
from pathlib import Path
import struct,hashlib
root=Path(__file__).resolve().parents[1]
import sys
from icon_lossless import pixels
b=(Path(sys.argv[1]) if len(sys.argv)>1 else root/'out/TaskbarMonitor.exe').read_bytes()
def u32(i):return struct.unpack_from('<I',b,i)[0]
def u16(i):return struct.unpack_from('<H',b,i)[0]
pe=u32(60);assert b[pe:pe+4]==b'PE\x00\x00' and u16(pe+4)==0x8664
opt=pe+24;assert u16(opt)==0x20b and u16(opt+68)==2
sections=opt+u16(pe+20)
def offset(rva):
    for n in range(u16(pe+6)):
        s=sections+n*40
        if u32(s+12)<=rva<u32(s+12)+u32(s+16):return u32(s+20)+rva-u32(s+12)
    raise ValueError(rva)
r=offset(u32(opt+128))
def entries(d):
    for i in range(u16(d+12)+u16(d+14)):
        a=d+16+8*i
        yield u32(a),r+(u32(a+4)&0x7fffffff)
def resource(kind,ident):
    parent=dict(entries(r))[kind]
    node=dict(entries(parent))[ident]
    _,leaf=next(entries(node))
    start=offset(u32(leaf))
    return b[start:start+u32(leaf+4)]
def res(name):return (root/'resources'/name).read_bytes()
assert resource(24,1)==res('app.manifest')
assert resource(24,2)==res('cleaner-dialog.manifest')
sys=resource(10,207)
assert sys==res('HAWK.sys') and len(sys)==176840
assert hashlib.sha256(sys).hexdigest()=='9bb1cf4d429abef96da1b7ca59120d85956c58cac764886280afe03dc56a5935'
icon=res('icon.ico');group=resource(14,101)
assert icon[:6]==group[:6]
for i in range(struct.unpack_from('<H',icon,4)[0]):
    n,pos=struct.unpack_from('<II',icon,6+16*i+8)
    ident=struct.unpack_from('<H',group,6+14*i+12)[0]
    frame=resource(3,ident);source=icon[pos:pos+n];packed=res('icon-packed.ico')
    pn,po=struct.unpack_from('<II',packed,6+16*i+8);assert frame==packed[po:po+pn]
    assert group[6+14*i:6+14*i+8]==icon[6+16*i:6+16*i+8]
    if source!=frame:assert pixels(source) is not None and pixels(source)==pixels(frame)
for value in ['Daily-emo TaskBar Controller','--scheduled-admin','--logon-admin','试跑管理员任务','Microsoft.WindowsAppRuntime.1.8','DailyEmo.TaskBar.Greenfield']:
    assert value.encode('utf-16le') in b,value
assert 'TaskBarTemp'.encode('utf-16le') not in b
print('PASS x64 GUI, driver, manifests, icon frames, WinUI and launch markers',len(b),hashlib.sha256(b).hexdigest())
