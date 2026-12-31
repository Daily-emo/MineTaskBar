// Read the outer PE as resources only, never as executable code. The original
// driver is opened for read, never staged, loaded, or passed to a service.
#include <winsock2.h>
#include "../src/temperature/hawk.hpp"
#include <cstdio>
#include <vector>

namespace {
using namespace tb::hawk_detail;
struct DataFile {
    HMODULE image{};
    ~DataFile(){if(image)FreeLibrary(image);}
};
unsigned checks{};
#define verifyCheck(cond) do{if(!(cond)){std::fprintf(stderr,"FAIL resource test line %d: %s, Win32=%lu\n",__LINE__,#cond,GetLastError());return 1;}++checks;}while(0)
}

int wmain(int argc,wchar_t** argv){
    if(argc!=3){std::fputs("Usage: driver_resource.exe <packed-program.exe> <original-HAWK.sys>\n",stderr);return 2;}
    wchar_t full[32768]{};
    const auto n=GetFullPathNameW(argv[1],DWORD(std::size(full)),full,nullptr);
    verifyCheck(n&&n<std::size(full));
    DataFile pe{LoadLibraryExW(full,nullptr,LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE|LOAD_LIBRARY_AS_IMAGE_RESOURCE)};
    verifyCheck(pe.image);
    auto r=FindResourceW(pe.image,MAKEINTRESOURCEW(207),MAKEINTRESOURCEW(10));
    verifyCheck(r);
    const DWORD size=SizeofResource(pe.image,r);
    auto loaded=LoadResource(pe.image,r);
    const auto* packed=loaded?static_cast<const unsigned char*>(LockResource(loaded)):nullptr;
    verifyCheck(packed&&size>8&&size<DriverBytes&&std::memcmp(packed,"MTBLZMS1",8)==0);

    Handle source{CreateFileW(argv[2],GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr)};
    verifyCheck(source.good()&&sha256Matches(source.h));
    LARGE_INTEGER zero{};DWORD read{};
    std::vector<unsigned char> raw(DriverBytes);
    verifyCheck(SetFilePointerEx(source.h,zero,nullptr,FILE_BEGIN));
    verifyCheck(ReadFile(source.h,raw.data(),DriverBytes,&read,nullptr)&&read==DriverBytes);

    std::unique_ptr<unsigned char[]> unpacked;
    auto decode=[&](const void* data,DWORD bytes){
        unpacked.reset();
        return verifiedDriverResource<DriverBytes>(data,bytes,unpacked,sha256Bytes);
    };
    const auto* decoded=decode(packed,size);
    verifyCheck(decoded&&decoded==unpacked.get()&&!std::memcmp(decoded,raw.data(),DriverBytes));
    verifyCheck(decode(raw.data(),DriverBytes)==raw.data()&&!unpacked);
    verifyCheck(!decode(nullptr,0));
    verifyCheck(!decode(packed,8));
    verifyCheck(!decode(packed,size/2));
    verifyCheck(!decode(packed,size-1));
    verifyCheck(!decode(raw.data(),DriverBytes+1));
    std::vector<unsigned char> malformed(packed,packed+size);
    malformed[0]^=1;
    verifyCheck(!decode(malformed.data(),size));
    malformed[0]^=1;
    malformed[size/2]^=0x40;
    verifyCheck(!decode(malformed.data(),size));
    raw[DriverBytes/2]^=0x04;
    verifyCheck(!decode(raw.data(),DriverBytes));
    std::printf("PASS %u resource checks: RCDATA 207 %lu -> %lu bytes, pinned SHA-256, exact source, "
                "legacy format, truncation, corruption and invalid limits. No driver loaded.\n",
                checks,size,DriverBytes);
    return 0;
}
