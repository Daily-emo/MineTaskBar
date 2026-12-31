"""Validate the one public X.Y.Z version against the native Windows resources."""
import re
from pathlib import Path
import struct


def project_version(root: Path) -> str:
    model = (root / 'src/update/model.hpp').read_text(encoding='utf-8')
    match = re.search(r'\bVersion\s+current\s*\{\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*\}', model)
    if not match or any(len(s) > 5 or not s.isascii() or str(int(s)) != s or int(s) > 65535
                        for s in match.groups()):
        raise ValueError('Expected a canonical X.Y.Z version in src/update/model.hpp')
    version = '.'.join(match.groups())
    rc = (root / 'resources/app.rc').read_text(encoding='utf-8-sig')
    numeric = r'\s*,\s*'.join((*match.groups(), '0'))
    for key in ('FILEVERSION', 'PRODUCTVERSION'):
        if not re.search(r'^\s*' + key + r'\s+' + numeric + r'\s*$', rc, re.MULTILINE):
            raise ValueError(f'Version mismatch in app.rc: {key}')
    for key in ('FileVersion', 'ProductVersion'):
        if f'VALUE "{key}", "{version}"' not in rc:
            raise ValueError(f'Version mismatch in app.rc: {key}')
    manifest = (root / 'resources/app.manifest').read_text(encoding='utf-8-sig')
    if f'assemblyIdentity version="{version}.0"' not in manifest:
        raise ValueError('Version mismatch in app.manifest')
    return version


def check_image_version(resource, version: str):
    """Windows file/product version tuples have four slots. Leave the last zero."""
    raw = resource(16, 1)
    key = 'VS_VERSION_INFO\0'.encode('utf-16le')
    if not raw or raw[6:6+len(key)] != key or struct.unpack_from('<H', raw, 2)[0] != 52:
        raise ValueError('Missing Windows version information')
    fixed = struct.unpack_from('<13I', raw, (6+len(key)+3) & ~3)
    major, minor, patch = map(int, version.split('.'))
    if fixed[0] != 0xFEEF04BD or fixed[2:6] != ((major << 16) | minor, patch << 16) * 2:
        raise ValueError('EXE file/product version differs from model.hpp')
