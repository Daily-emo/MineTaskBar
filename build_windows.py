"""Build the Windows x64 app or exercise its local tests. See docs/BUILD.md."""
import argparse
import hashlib
import os
from pathlib import Path
from version_info import project_version
import shutil
import subprocess
import sys
import tempfile
from driver_payload import pack_driver
from pe_resources import current_image, gui_resources


ROOT = Path(__file__).resolve().parent
OUT = ROOT / 'out'
BUILD = OUT / 'Build'
RELEASE = OUT / 'release'
TESTS = ROOT / 'tests'
RESOURCES = ROOT / 'resources'
LIBS = (
    'bcrypt wintrust advapi32 shell32 user32 gdi32 dwmapi winhttp version ole32 oleaut32 '
    'uuid comctl32 ntdll iphlpapi pdh api-ms-win-core-winrt-l1-1-0 '
    'api-ms-win-core-winrt-error-l1-1-0 api-ms-win-core-winrt-error-l1-1-1 '
    'api-ms-win-core-winrt-string-l1-1-0'
).split()


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def verify(image):
    subprocess.run([sys.executable, '-B', '-X', 'utf8', TESTS / 'verify_exe.py', image], check=True)


def publish(image, version, dest_dir=RELEASE):
    """Collect the verified local release only. Never update the tagged docs automatically."""
    notes = (RESOURCES / 'update-notes.txt').read_text(encoding='utf-8').strip()
    if not notes or len(notes.encode('utf-16le')) > 320 or any(
            ord(c) < 32 or 0x7f <= ord(c) <= 0x9f or 0x2028 <= ord(c) <= 0x202e or
            0x2066 <= ord(c) <= 0x2069 or ord(c) == 0xfeff for c in notes):
        sys.exit('Expected single-line UTF-8 notes no longer than 160 UTF-16 code units')
    if not 0 < image.stat().st_size <= 32 * 1024 * 1024:
        sys.exit('Release image is outside the updater size limit')
    dest_dir.mkdir(exist_ok=True, parents=True)
    dest = dest_dir / 'TaskbarMonitor.exe'
    shutil.copy2(image, dest)
    sums = f'{digest(dest)}  {dest.name}\n'
    (dest_dir / 'SHA256SUMS.txt').write_text(sums, encoding='utf-8', newline='\n')
    for filename in ('HAWK.sys', 'icon.ico', 'icon-packed.ico'):
        sums += f'{digest(RESOURCES / filename)}  resources/{filename}\n'
    sums += f'# size={dest.stat().st_size}\n# notes={notes}\n'
    (dest_dir / f'SHA256SUMS-{version}.txt').write_text(sums, encoding='utf-8', newline='\n')
    return dest


def tests(zig, cache, common, version, live):
    image = current_image(ROOT)
    catalog = image.parent / f'SHA256SUMS-{version}.txt'
    if not image.is_file() or not catalog.is_file():
        sys.exit('Build the current image first: python -B build_windows.py --name candidate')
    verify(image)

    def run(*cmd):
        subprocess.run(list(map(str, cmd)), cwd=cache, check=True)

    # Zig -Oz defines NDEBUG. Keep all assertions active in the test executables.
    common = common + ['-fno-rtti', '-UNDEBUG']
    for name in ('history_scale', 'percent_check', 'launch_test', 'settings_trend', 'temperature_test',
                 'local_test', 'temperature_deadline', 'thermal_persistence', 'history_persistence', 'preferences_persistence',
                 'runtime_schedule', 'placement_policy', 'temperature_deadline_sampler', 'sampling_history_persistence'):
        persistence = name.endswith('_persistence') and name != 'thermal_persistence'
        binary = cache / (name + '.exe')
        run(zig, 'c++', *common, '-std=c++20', '-DNOMINMAX', '-I', ROOT / 'src',
            TESTS / (name + '.cpp'), '-o', binary, '-s', '-luser32', *(['-municode'] if persistence else []))
        if persistence:
            with tempfile.TemporaryDirectory(dir=cache) as tmp:
                run(binary, Path(tmp) / 'sample')
        else:
            run(binary)

    # Explicit asInvoker manifest for the console harnesses.
    shutil.copy2(RESOURCES / 'app.manifest', cache / 'app.manifest')
    (cache / 'checks.rc').write_text('1 24 "app.manifest"\n', encoding='ascii')
    run(zig, 'rc', '/fo', 'checks.res', 'checks.rc')
    decoder = cache / 'driver_resource.exe'
    run(zig, 'c++', *common, '-std=c++20', '-DNOMINMAX', '-DNTDDI_VERSION=0x0A00000C',
        TESTS / 'driver_resource.cpp', 'checks.res', '-lbcrypt', '-municode', '-s', '-o', decoder)
    run(decoder, image, RESOURCES / 'HAWK.sys')
    for name in ('update_github', 'update_verify', 'update_controller'):
        binary = cache / (name + '.exe')
        run(zig, 'c++', *common, '-std=c++20', '-DNOMINMAX', TESTS / (name + '.cpp'),
            'checks.res', '-lwinhttp', '-lbcrypt', '-lversion', '-ladvapi32', '-s', '-o', binary,
            *(['-municode'] if name == 'update_verify' else []))
        if name == 'update_verify':
            run(binary, image, version, catalog)
        else:
            run(binary, *(['--live'] if live else []))
    run(sys.executable, '-B', '-X', 'utf8', TESTS / 'handoff_fixture.py', zig)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--name', default='candidate', choices=('release', 'candidate', 'preview', 'test', 'size', 'counters'))
    parser.add_argument('--no-lto', action='store_true', help='Disable application link-time optimization.')
    parser.add_argument('--live', action='store_true', help='With test only, check the public release in memory.')
    args = parser.parse_args()
    if args.live and args.name != 'test':
        parser.error('--live is only available with --name test')
    if not os.environ.get('WINUI_TOOLS'):
        parser.error('Set WINUI_TOOLS to the directory containing Zig and projection/ (see docs/BUILD.md).')
    tools = Path(os.environ['WINUI_TOOLS']).resolve()
    zig = tools / 'zig-x86_64-windows-0.17.1/zig.exe'
    if not zig.is_file():
        parser.error(f'Zig compiler not found at {zig}')
    if args.name not in ('test', 'counters'):
        if not os.environ.get('WINUI_INTEROP'):
            parser.error('Set WINUI_INTEROP to the Windows App SDK interop include directory.')
        interop = Path(os.environ['WINUI_INTEROP']).resolve()
        for header in (tools / 'projection/winrt/Microsoft.UI.Xaml.h', interop / 'winrt/Microsoft.UI.Interop.h'):
            if not header.is_file():
                parser.error(f'Missing header: {header}')
    version = project_version(ROOT)
    cache = BUILD / ('logic' if args.name == 'test' else args.name)
    cache.mkdir(exist_ok=True, parents=True)
    os.environ.update(TEMP=str(cache), TMP=str(cache), ZIG_LOCAL_CACHE_DIR=str(cache / 'local'),
                      ZIG_GLOBAL_CACHE_DIR=str(BUILD / 'zig-global'))

    def run(*cmd, cwd=cache):
        subprocess.run(list(map(str, cmd)), check=True, cwd=cwd)

    run(zig, 'version')
    common = '-target x86_64-windows-gnu -DUNICODE -D_UNICODE -Oz'.split()
    if args.name == 'counters':
        binary = cache / 'system_source_modes.exe'
        run(zig, 'c++', *common, '-fno-rtti', '-UNDEBUG', '-std=c++20', '-DNOMINMAX',
            TESTS / 'system_source_modes.cpp', '-o', binary, '-s', '-lntdll', '-liphlpapi', '-lpdh')
        run(binary)
        return
    if args.name == 'test':
        tests(zig, cache, common, version, args.live)
        return
    preview = args.name == 'preview'
    resources = cache / 'resources'
    shutil.copytree(RESOURCES, resources, dirs_exist_ok=True, ignore=shutil.ignore_patterns('HAWK.sys'))
    (cache/'.build').mkdir(exist_ok=True)
    # Rewrite only the cached resource script. The preview never carries a driver.
    rc = resources/'app.rc'
    script = rc.read_bytes()
    original = b'207 RCDATA "HAWK.sys"'
    if script.count(original) != 1:
        sys.exit('Unexpected driver resource declaration')
    replacement = b''
    if not preview:
        payload = pack_driver((RESOURCES / 'HAWK.sys').read_bytes())
        (cache/'.build/HAWK.lzms').write_bytes(payload)
        replacement = b'207 RCDATA "../.build/HAWK.lzms"'
    rc.write_bytes(script.replace(original, replacement))
    shutil.copyfile(RESOURCES / 'icon-packed.ico', cache / '.build/companion-icon.ico')
    run(zig, 'rc', '/fo', '../app.res', 'app.rc', cwd=resources)
    link = common + '-DNDEBUG -ffunction-sections -fdata-sections -g0'.split()
    flags = link if args.no_lto else link + ['-flto']
    run(zig, 'cc', *flags, '-std=c17', '-c', ROOT / 'src/cleaner/engine.c', '-o', 'engine.obj')
    entry = ROOT / ('tests/history_preview.cpp' if preview else 'src/main.cpp')
    run(zig, 'c++', '-fno-rtti', *flags, '-std=c++20', '-DNOMINMAX', '-fms-extensions', '-DNTDDI_VERSION=0x0A00000C',
        '-DWINRT_NO_SOURCE_LOCATION', '-DWINRT_LEAN_AND_MEAN', *(['-DMINE_HISTORY_PREVIEW'] if preview else []),
        '-I', tools / 'projection', '-I', interop, '-I', ROOT / 'src', '-I', cache, '-c', entry, '-o', 'main.obj')
    run(zig, 'c++', '-fno-rtti', *link, 'main.obj', 'engine.obj', 'app.res', '-o', 'image.exe', '-municode',
        '-Wl,--subsystem,windows', '-Wl,--gc-sections', *['-l' + lib for lib in LIBS], '-s')
    image = cache / 'image.exe'
    if preview:
        data = image.read_bytes()
        if (gui_resources(data)(10, 207) is not None or (RESOURCES / 'HAWK.sys').read_bytes() in data
                or 'TaskbarMonitorHawk'.encode('utf-16le') in data):
            sys.exit('Unexpected driver dependency in history preview')
    else:
        if gui_resources(image.read_bytes())(10, 207) != payload:
            sys.exit('Unexpected Windows driver resource')
        verify(image)
        if not args.no_lto and image.stat().st_size >= 1_000_000:
            print('Warning: image exceeds the sub-1 MB size target', file=sys.stderr)
    if args.name in ('candidate', 'release'):
        image = publish(image, version, OUT / args.name)
    print(image, image.stat().st_size, digest(image))


if __name__ == '__main__':
    main()
