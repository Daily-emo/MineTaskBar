"""Validate the actual x64 GUI image and its embedded resources without executing it."""
from pathlib import Path
import hashlib
import struct
import sys

if not __debug__:
    sys.exit('Run the image checks without Python -O so assertions stay enabled')

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root))
from driver_payload import unpack_driver
from version_info import project_version, check_image_version
from pe_resources import current_image, gui_resources
from icon_lossless import pixels

target = Path(sys.argv[1]) if len(sys.argv) > 1 else current_image(root)
b = target.read_bytes()
resource=gui_resources(b)
version=project_version(root)
check_image_version(resource,version)
opt=struct.unpack_from('<I',b,60)[0]+24
assert struct.unpack_from('<II',b,opt+112+14*8)==(0,0), 'Expected a native image'
def res(name):return (root/'resources'/name).read_bytes()
assert resource(24,1)==res('app.manifest')
assert resource(24,2)==res('cleaner-dialog.manifest')
payload=resource(10,207)
assert payload and unpack_driver(payload)==res('HAWK.sys')
print('PASS resource 207',len(payload),'bytes, restored original HAWK.sys')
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
print(f'PASS x64 GUI {version}, driver, manifests, icon frames, WinUI and launch markers',len(b),hashlib.sha256(b).hexdigest())
