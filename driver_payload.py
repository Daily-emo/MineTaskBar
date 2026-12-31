"""Lossless resource 207 for the Windows build. Keep the upstream file unchanged."""
import ctypes as c
import hashlib

MAGIC = b'MTBLZMS1'
RAW_SIZE = 176840
DIGEST = '9bb1cf4d429abef96da1b7ca59120d85956c58cac764886280afe03dc56a5935'


def _lzms(data, *, encode):
    # Keep ctypes.WinDLL lazy so the Linux cross-build can verify a raw resource.
    dll = c.WinDLL('cabinet.dll', use_last_error=True, winmode=0x800)  # SYSTEM32
    if encode:
        create, process, close = dll.CreateCompressor, dll.Compress, dll.CloseCompressor
    else:
        create, process, close = dll.CreateDecompressor, dll.Decompress, dll.CloseDecompressor
    create.argtypes = [c.c_uint32, c.c_void_p, c.POINTER(c.c_void_p)]
    process.argtypes = [c.c_void_p, c.c_void_p, c.c_size_t, c.c_void_p, c.c_size_t, c.POINTER(c.c_size_t)]
    close.argtypes = [c.c_void_p]
    handle = c.c_void_p()
    result = c.create_string_buffer(2 * RAW_SIZE if encode else RAW_SIZE)
    written = c.c_size_t()
    if not create(5, None, c.byref(handle)):  # COMPRESS_ALGORITHM_LZMS, buffer mode
        raise c.WinError(c.get_last_error())
    try:
        if not process(handle, data, len(data), result, len(result), c.byref(written)):
            raise c.WinError(c.get_last_error())
        return result.raw[:written.value]
    finally:
        close(handle)


def unpack_driver(resource):
    raw = resource
    if len(MAGIC) < len(resource) < RAW_SIZE and resource.startswith(MAGIC):
        raw = _lzms(resource[len(MAGIC):], encode=False)
    if len(raw) != RAW_SIZE or hashlib.sha256(raw).hexdigest() != DIGEST:
        raise ValueError('Unexpected HAWK.sys length or SHA-256')
    return raw


def pack_driver(raw):
    if len(raw) != RAW_SIZE or hashlib.sha256(raw).hexdigest() != DIGEST:
        raise ValueError('Unexpected HAWK.sys input')
    packed = MAGIC + _lzms(raw, encode=True)
    if len(packed) >= RAW_SIZE or unpack_driver(packed) != raw:
        raise ValueError('Driver resource failed round-trip verification')
    return packed
