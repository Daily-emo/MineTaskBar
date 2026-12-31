"""Build the actual TaskbarMonitor in a Linux environment, using Zig 0.14.1 and native C++/WinRT."""
import os, subprocess, sys, shutil, hashlib
from pathlib import Path
from zipfile import ZipFile
sys.dont_write_bytecode = True
from build_windows import LIBS, ROOT, OUT, project_version, verify, publish, digest

root=ROOT
version=project_version(root)
os.chdir(root)
out=OUT
cache=out/'Build/linux'
cache.mkdir(parents=True,exist_ok=True)
os.environ.update(TMPDIR=str(cache),ZIG_LOCAL_CACHE_DIR=str(cache/'local'),ZIG_GLOBAL_CACHE_DIR=str(cache/'zig-global'))
zig=shutil.which(os.getenv("ZIG","zig"))
if not zig:sys.exit("Set ZIG to an absolute path to Zig 0.14.1")
zig=Path(zig).resolve()
def run(*args,cwd=root):
    subprocess.run(list(map(str,args)),cwd=cwd,check=True)
def fetch(url,target):
    if not target.is_file():
        part=target.with_suffix('.part')
        run("curl","-fSL","--retry","2","-o",part,url)
        part.replace(target)
def project():
    temp=Path(os.environ.get('MINE_BUILDER',cache/'tools')).resolve()/'WinUI-Linux'
    temp.mkdir(parents=True,exist_ok=True)
    for repo,commit in [('cppwinrt','de3af5715a9c7bf7a188aa16d949888bd2bf72d1'),('winmd','e3b05fe93b8cb69147f35f0e3610480f65e3ddf6')]:
        dest=temp/(repo+'.zip')
        fetch(f'https://codeload.github.com/microsoft/{repo}/zip/{commit}',dest)
        with ZipFile(dest) as z:
            if z.comment.decode()!=commit:raise ValueError(repo)
            z.extractall(temp)
            folders=temp/z.namelist()[0]
            if repo=='cppwinrt':cpp=folders
            else:md=folders
    gen=temp/'gen';gen.mkdir(exist_ok=True)
    args=('g++','-std=c++17','-DCPPWINRT_VERSION_STRING="3.0.0.0"')
    run(*args,'-I'+str(cpp/'cppwinrt'),cpp/'prebuild/main.cpp','-o',gen/'pre')
    run(gen/'pre',cpp/'strings',gen)
    run(*args,'-I'+str(gen),'-I'+str(md/'src'),cpp/'cppwinrt/main.cpp',gen/'strings.cpp','-o',gen/'cppwinrt','-pthread')
    meta=temp/'md';meta.mkdir(exist_ok=True)
    headers=cache/'headers';(headers/'winrt').mkdir(parents=True,exist_ok=True)
    for name,ver,sha in [
      ('microsoft.windowsappsdk.winui','1.8.250906003','5792d98965490e8871b31c9c34ed9c6b0392da0a444c929abf93b1f4802b2126'),
      ('microsoft.windowsappsdk.interactiveexperiences','1.8.250906004','454b682994bbbcf3f5029f42fa1aebff72b0bb29dde1ca6e1e99cae264c74451'),
      ('microsoft.windowsappsdk.foundation','1.8.250906002','77acb164613b71b55924e22f60da7c94f78ab9ebd426395f49e79ca3a0bea77c'),
      ('microsoft.windows.sdk.contracts','10.0.26100.3916','3b30cfcca11e5c9c36bcefe5ed79da651b1c60fa838c18cd1165a4b1b399b63f'),
      ('microsoft.web.webview2','1.0.3179.45','70bd381c5d67f97a6a80294001cde125ab5b24b6d36098ad901d8e15efd752d0')]:
        item=f'{name}.{ver}.nupkg'
        target=temp/item
        fetch(f'https://api.nuget.org/v3-flatcontainer/{name}/{ver}/{item}',target)
        if hashlib.sha256(target.read_bytes()).hexdigest()!=sha:raise ValueError(item)
        with ZipFile(target) as z:
            for path in z.namelist():
                if path.endswith('.winmd'):(meta/Path(path).name).write_bytes(z.read(path))
                if path=='include/winrt/Microsoft.UI.Interop.h':(headers/'winrt/Microsoft.UI.Interop.h').write_bytes(z.read(path))
    run(gen/'cppwinrt','-input',meta,'-output',headers,'-base')
    (headers/'.ready').write_text('ok')
    return headers
if 'WINRT_HEADERS' in os.environ:headers=Path(os.environ['WINRT_HEADERS']).resolve()
elif (cache/'headers/.ready').is_file():headers=cache/'headers'
else:headers=project()
shutil.copytree(root/'resources',cache/'resources',dirs_exist_ok=True)
(cache/'.build').mkdir(exist_ok=True)
shutil.copyfile('resources/icon-packed.ico',cache/'.build/companion-icon.ico')
run(zig,'rc','/fo','../app.res','app.rc',cwd=cache/'resources')
common=('-target','x86_64-windows-gnu','-DUNICODE','-D_UNICODE')
run(zig,'cc',*common,'-std=c17','-Oz','-DNDEBUG','-ffunction-sections','-fdata-sections','-c','src/cleaner/engine.c','-o',cache/'engine.obj')
cxx=(zig,'c++',*common,'-fno-rtti','-std=c++20','-DNOMINMAX')
run(*cxx,'-fms-extensions','-DNTDDI_VERSION=0x0A00000C','-I'+str(headers),'-Oz','-DNDEBUG','-ffunction-sections','-fdata-sections','-g0','-DWINRT_NO_SOURCE_LOCATION','-DWINRT_LEAN_AND_MEAN','-c','src/main.cpp','-o',cache/'main.obj')
exe=cache/'TaskbarMonitor.exe'
run(*cxx,'-Oz',cache/'main.obj',cache/'engine.obj',cache/'app.res','-o',exe,'-municode','-Wl,--subsystem,windows','-Wl,--gc-sections',*['-l'+lib for lib in LIBS],'-s')
verify(exe)
target=publish(exe, version)
print(target, target.stat().st_size, digest(target))
