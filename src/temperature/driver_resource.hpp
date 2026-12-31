#pragma once
#include <windows.h>
#include <compressapi.h>
#include <cstring>
#include <memory>
#include <new>

namespace tb::hawk_detail {
// The system codec is needed only while provisioning a packed resource. Never
// use a size from the compressed stream to allocate the output or write a file.
template<DWORD RawSize>
inline const void* verifiedDriverResource(const void* resource,DWORD size,
             std::unique_ptr<unsigned char[]>& buffer,bool (*verify)(const void*,DWORD)) noexcept {
    constexpr char tag[]="MTBLZMS1";
    constexpr DWORD prefix=sizeof(tag)-1;
    if(!resource||!verify||size<=prefix||size>RawSize)return nullptr;
    // Older releases and the cross-build embed the exact original bytes.
    if(size==RawSize)return verify(resource,size)?resource:nullptr;
    if(std::memcmp(resource,tag,prefix)!=0)return nullptr;

    HMODULE cabinet=LoadLibraryExW(L"cabinet.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!cabinet)return nullptr;
    const auto create=reinterpret_cast<decltype(&CreateDecompressor)>(GetProcAddress(cabinet,"CreateDecompressor"));
    const auto decompress=reinterpret_cast<decltype(&Decompress)>(GetProcAddress(cabinet,"Decompress"));
    const auto close=reinterpret_cast<decltype(&CloseDecompressor)>(GetProcAddress(cabinet,"CloseDecompressor"));
    DECOMPRESSOR_HANDLE decoder{};
    SIZE_T actual{};
    bool valid=false;
    if(create&&decompress&&close&&create(COMPRESS_ALGORITHM_LZMS,nullptr,&decoder)){
        buffer.reset(new(std::nothrow) unsigned char[RawSize]);
        // The Windows Compression API declares its read-only input as PVOID.
        auto src=static_cast<const unsigned char*>(resource)+prefix;
        valid=buffer&&decompress(decoder,const_cast<unsigned char*>(src),size-prefix,
                                 buffer.get(),RawSize,&actual)&&actual==RawSize;
        close(decoder);
    }
    FreeLibrary(cabinet);
    return valid&&verify(buffer.get(),RawSize)?buffer.get():nullptr;
}
}
