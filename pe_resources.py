"""Read numbered resources from a local x64 GUI build without launching it."""
import os
import struct


def gui_resources(data):
    """Return a resource(kind, identifier) lookup. Missing entries return None."""
    def u32(i):
        return struct.unpack_from('<I', data, i)[0]

    def u16(i):
        return struct.unpack_from('<H', data, i)[0]

    pe = u32(60)
    opt = pe + 24
    if (data[:2] != b'MZ' or data[pe:pe+4] != b'PE\0\0' or u16(pe+4) != 0x8664
            or u16(opt) != 0x20b or u16(opt+68) != 2):
        raise ValueError('Expected an x64 Windows GUI image')
    sections = opt + u16(pe+20)

    def offset(rva):
        for n in range(u16(pe+6)):
            section = sections + n * 40
            delta = rva - u32(section+12)
            if 0 <= delta < u32(section+16):
                return u32(section+20) + delta
        raise ValueError(f'No section contains RVA {rva:#x}')

    root = offset(u32(opt+128))

    def entries(directory):
        count = u16(directory+12) + u16(directory+14)
        for i in range(count):
            entry = directory + 16 + 8 * i
            yield u32(entry), root + (u32(entry+4) & 0x7fffffff)

    def resource(kind, identifier):
        directory = root
        for key in (kind, identifier):
            directory = dict(entries(directory)).get(key)
            if directory is None:
                return None
        # Project resources have a single language variant per numeric ID.
        _, leaf = next(entries(directory))
        start = offset(u32(leaf))
        end = start + u32(leaf+4)
        if end > len(data):
            raise ValueError('Truncated PE resource')
        return data[start:end]

    return resource

def current_image(src):
    """Match the full manifest, including the build number, before picking a test image."""
    expected = (src/'resources/app.manifest').read_bytes()
    # The optional Linux cross-build writes raw resources to release only.
    targets = ('candidate', 'release') if os.name == 'nt' else ('release',)
    for name in targets:
        path = src/'out'/name/'TaskbarMonitor.exe'
        if path.is_file() and gui_resources(path.read_bytes())(24, 1) == expected:
            return path
    raise FileNotFoundError('Build the current source version before running the image tests')
