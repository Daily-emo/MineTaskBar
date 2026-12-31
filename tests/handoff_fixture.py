"""Exercise the real local handoff using driver-free, self-contained GUI fixtures."""
from pathlib import Path
from contextlib import contextmanager
from ctypes import WinDLL, c_void_p, c_wchar_p, c_uint32, c_int, get_last_error
import hashlib
import os
import re
import struct
import subprocess
import sys
import tempfile
import time

src = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(src))
from pe_resources import gui_resources
logic = src / 'out' / 'Build' / 'logic'
match=re.search(r'FILEVERSION\s+(\d+),(\d+),(\d+),(\d+)', (src/'resources/app.rc').read_text(encoding='utf-8-sig'))
if not match or int(match[4])!=0:
    raise RuntimeError('Windows FILEVERSION must be X,Y,Z,0')
major,minor,patch=map(int,match.groups()[:3])
if major>65535 or minor>=65535 or patch>=65535:
    raise RuntimeError('The handoff fixtures require a representable next patch and next minor version')
versions=[f'{major}.{minor}.{patch}', f'{major}.{minor}.{patch+1}', f'{major}.{minor+1}.0']
kernel = WinDLL('kernel32', use_last_error=True)
kernel.CreateFileW.argtypes = [c_wchar_p, c_uint32, c_uint32, c_void_p, c_uint32, c_uint32, c_void_p]
kernel.CreateFileW.restype = c_void_p
kernel.OpenProcess.argtypes = [c_uint32, c_int, c_uint32]
kernel.OpenProcess.restype = c_void_p
kernel.WaitForSingleObject.argtypes = [c_void_p, c_uint32]
kernel.WaitForSingleObject.restype = c_uint32
kernel.CloseHandle.argtypes = [c_void_p]
kernel.CloseHandle.restype = c_int


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


@contextmanager
def pin(app, locked):
    # Allow reads and process creation but deny replacement for this test case.
    handle = None
    if locked:
        handle = kernel.CreateFileW(str(app), 0x80000000, 1, None, 3, 0x80, None)
        require(handle not in (None, c_void_p(-1).value), f'cannot lock fixture: {get_last_error()}')
    try:
        yield
    finally:
        if handle:
            kernel.CloseHandle(handle)


def compile_fixtures(zig, root):
    def run(*args):
        subprocess.run([str(zig), *map(str, args)], cwd=root, check=True)
    flags = ['-target', 'x86_64-windows-gnu', '-DUNICODE', '-D_UNICODE', '-Oz', '-std=c++20',
             '-fno-rtti', '-DNOMINMAX', '-DMINE_UPDATE_FIXTURE']
    run('c++', *flags, '-c', src / 'tests' / 'handoff_fixture.cpp', '-o', 'fixture.obj')
    rc = (src/'resources/app.rc').read_text(encoding='utf-8-sig')
    # Keep only the first manifest and the version resource, never copy the driver or icons.
    rc = '1 24 "app.manifest"\n' + rc[rc.index('#pragma code_page'):]
    manifest = (src/'resources/app.manifest').read_text(encoding='utf-8-sig')
    require('asInvoker' in manifest and not re.search(r'RCDATA|\bICON\b|HAWK|cleaner-dialog', rc, re.I),
            'unexpected fixture resources')
    result = []
    for index,version in enumerate(versions):
        full = version+'.0'  # Windows version resources and manifests require four numeric fields.
        body, n1 = re.subn(r'(?m)^(\s*(?:FILEVERSION|PRODUCTVERSION)\s+)\d+,\d+,\d+,\d+',
                           lambda m: m[1]+full.replace('.',','), rc)
        body, n2 = re.subn(r'(VALUE\s+"(?:FileVersion|ProductVersion)",\s*")\d+\.\d+\.\d+"',
                           lambda m: m[1]+version+'"', body)
        desc, n3 = re.subn(r'(<assemblyIdentity\s+version=")\d+\.\d+\.\d+\.\d+"',
                           lambda m: m[1]+full+'"', manifest)
        require((n1, n2, n3)==(2, 2, 1), 'version resource schema changed')
        (root/'app.rc').write_text(body, encoding='utf-8')
        (root/'app.manifest').write_text(desc, encoding='utf-8')
        res = f'app-{index}.res'
        target = root/f'fixture-{index}.exe'
        run('rc', '/fo', res, 'app.rc')
        run('c++', *flags, 'fixture.obj', res, '-o', target, '-s', '-municode',
            '-Wl,--subsystem,windows', '-lbcrypt', '-lversion')
        data = target.read_bytes()
        require(b'winhttp.dll' not in data.lower(),'test fixture unexpectedly links to WinHTTP')
        require(gui_resources(data)(10,207) is None and 'TaskbarMonitorHawk'.encode('utf-16le') not in data and
                (src/'resources/HAWK.sys').read_bytes() not in data, 'fixture contains a driver')
        result.append(data)
    require(len(set(result))==3, 'fixture versions are identical')
    return result


def wait_marker(case, name, timeout=60):
    end = time.monotonic()+timeout
    target = case/name
    while time.monotonic()<end:
        try:
            errors = list(case.glob('failure-*.txt'))
            if errors:
                raise RuntimeError(errors[0].read_text(encoding='utf-16le'))
            message = target.read_text(encoding='utf-16le').split('\n', 1)
            if len(message)==2:
                pid, payload = message
                process = kernel.OpenProcess(0x100000, False, int(pid))
                if process:
                    try:
                        require(kernel.WaitForSingleObject(process, 10000)==0, 'fixture still running')
                    finally:
                        kernel.CloseHandle(process)
                else:
                    require(get_last_error()==87, 'unable to confirm fixture exit')
                return payload
        except (FileNotFoundError, PermissionError):
            pass
        time.sleep(.05)
    raise RuntimeError(f'{case.name}: did not receive {name}')


def setup_case(root, old, new, mode):
    case=root/('模拟更新 '+mode)
    case.mkdir()
    require(case.resolve().parent==root, 'test directory escaped')
    app=case/'TaskbarMonitor.exe'
    app.write_bytes(old)
    (case/'fixture-next.bin').write_bytes(new)
    sentinels={name: os.urandom(48) for name in ('TaskbarMonitor.ini','history_traffic.dat',
               'history_traffic.dat.bak','TaskbarMonitor.ini.redo','history_traffic.dat.redo')}
    for name,data in sentinels.items():
        (case/name).write_bytes(data)
    stamps={name:(case/name).stat().st_mtime_ns for name in sentinels}
    env=dict(os.environ, MINE_HANDOFF_TEST_DIR=str(case), MINE_HANDOFF_TEST_MODE=mode,
             MINE_HANDOFF_TEST_OLD=hashlib.sha256(old).hexdigest(),
             MINE_HANDOFF_TEST_NEW=hashlib.sha256(new).hexdigest())
    def check_data():
        for name,data in sentinels.items():
            path=case/name
            require(path.read_bytes()==data and path.stat().st_mtime_ns==stamps[name], f'{mode}: changed {name}')
    return case,app,env,check_data


def launch_fixture(app, env, flag, expected):
    proc=subprocess.Popen([str(app),flag],cwd=app.parent,env=env,creationflags=subprocess.CREATE_NO_WINDOW)
    code=proc.wait(timeout=30)
    if code!=expected:
        details=[f.read_text(encoding='utf-16le') for f in app.parent.glob('failure-*.txt')]
        raise RuntimeError(f'{app.parent.name} {flag}: got {code}, expected {expected} {details}')
    return code


def exercise(root, old, new, scenario):
    case,app,env,check_data=setup_case(root,old,new,scenario)
    success=scenario in ('success','minor','manual')
    resumed=scenario not in ('parent-abort','cancel')
    with pin(app,scenario=='locked'):
        code=launch_fixture(app,env,'--handoff-fixture',{'parent-abort':43,'cancel':42}.get(scenario,72))
        token=wait_marker(case,'parent.ready')
        require(re.fullmatch('[a-f0-9]{32}',token),'invalid handoff token')
        result='none'
        if scenario!='cancel':
            result=wait_marker(case,'worker.result')
            expected='0' if success else '5' if scenario=='parent-abort' else '6'
            require(result==expected,f'{scenario}: worker returned {result}, wanted {expected}')
        if resumed:
            running=wait_marker(case,'running.result')
            require(running==versions[2 if scenario=='minor' else int(success)],'wrong version started')
        else:
            require(not (case/'running.result').exists(),'uncommitted handoff restarted the program')
        require((case/'new.refused').exists()==(scenario=='child-fail'),'unexpected failed child')
        require(app.read_bytes()==(new if success else old),'wrong final EXE')
        leftovers=list(case.glob('TaskbarMonitor.update*'))
        # A running helper that Windows cannot delete can retain a verified
        # recovery copy only when its parent aborted the handoff.
        if leftovers:
            backup=case/f'TaskbarMonitor.update-{token}.previous.bak'
            require(scenario=='parent-abort' and leftovers==[backup] and backup.read_bytes()==old,
                    f'{scenario}: unexpected files after handoff: {leftovers}')
    check_data()
    print(f'PASS handoff {scenario}: parent={code}, helper={result}, data untouched',flush=True)


def rejected(root,old,new,scenario):
    case,app,env,check_data=setup_case(root,old,new,scenario)
    launch_fixture(app,env,'--handoff-fixture',0)
    require(wait_marker(case,'rejected.result')==scenario,f'{scenario}: expected rejection')
    require(app.read_bytes()==old and not (case/'worker.result').exists()
            and not (case/'running.result').exists(),f'{scenario}: process started or replaced after rejection')
    leftovers=list(case.glob('TaskbarMonitor.update*'))
    if scenario in ('changed-stage','busy-helper'):
        suffix='.part' if scenario=='changed-stage' else '.exe'
        require(len(leftovers)==1 and leftovers[0].suffix==suffix and leftovers[0].read_bytes()==b'test',
                f'{scenario}: foreign file changed or unexpected files retained')
    else:
        require(not leftovers,f'{scenario}: unexpected artifacts {leftovers}')
    check_data()
    print(f'PASS rejection {scenario}: original and data untouched',flush=True)


def nonzero_padding(new):
    # Supply a correct digest for the changed file so the PE version check,
    # not the first hash check, is responsible for rejecting its fourth field.
    raw=gui_resources(new)(16,1)
    require(raw and new.count(raw)==1 and raw[6:38]=='VS_VERSION_INFO\0'.encode('utf-16le'),
            'expected a single fixed version resource')
    fixed=new.index(raw)+40
    require(struct.unpack_from('<I',new,fixed)[0]==0xFEEF04BD,'invalid fixed version structure')
    altered=bytearray(new)
    for offset in (12,20):
        require(struct.unpack_from('<H',new,fixed+offset)[0]==0,'nonzero Windows version padding')
        struct.pack_into('<H',altered,fixed+offset,6)
    return bytes(altered)


def main():
    if len(sys.argv)!=2:
        raise SystemExit('usage: handoff_fixture.py <path to zig.exe>')
    zig=Path(sys.argv[1]).resolve(strict=True)
    require(zig.is_file() and zig.name.lower()=='zig.exe','expected installed Zig compiler')
    require(logic.resolve()==logic,'refusing redirected build directory')
    logic.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='handoff-',dir=logic) as tmp:
        root=Path(tmp).resolve()
        require(root.parent==logic and root.name.startswith('handoff-'),'unexpected workspace')
        old,new,next_minor=compile_fixtures(zig,root)
        for scenario in ('success','minor','manual','cancel','parent-abort','locked','missing','child-fail'):
            exercise(root,old,next_minor if scenario=='minor' else new,scenario)
        for scenario in ('manual-current','manual-invalid','bad-version','bad-size','same','older',
                         'changed-stage','busy-helper','padding'):
            rejected(root,old,nonzero_padding(new) if scenario=='padding' else new,scenario)


if __name__=='__main__':
    main()
