#pragma once
#include "model.hpp"
#include <winver.h>
#include <cstring>

namespace tb::update {
namespace image_detail {
using Bytes=std::span<const std::uint8_t>;
[[noreturn]] inline void invalid(){throw Error{L"更新文件不是有效的 x64 桌面程序。"};}
[[noreturn]] inline void identity(){throw Error{L"更新文件的产品信息不匹配。"};}

template<class T> inline T read(Bytes b,std::size_t at){
    if(at>b.size()||sizeof(T)>b.size()-at)invalid();
    T value{};
    std::memcpy(&value,b.data()+at,sizeof value);
    return value;
}

// Resolve RT_VERSION / 1 / Chinese (PRC) in the outer image only. The embedded
// HAWK driver has a VERSIONINFO of its own, so scanning for strings is unsafe.
inline Bytes versionResource(Bytes b){
    const auto dos=read<IMAGE_DOS_HEADER>(b,0);
    if(dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<LONG(sizeof dos))invalid();
    const auto nt=read<IMAGE_NT_HEADERS64>(b,std::size_t(dos.e_lfanew));
    const auto& f=nt.FileHeader;
    const auto& o=nt.OptionalHeader;
    const auto sections=std::size_t(dos.e_lfanew)+sizeof nt;
    if(nt.Signature!=IMAGE_NT_SIGNATURE || f.Machine!=IMAGE_FILE_MACHINE_AMD64 ||
       !(f.Characteristics&IMAGE_FILE_EXECUTABLE_IMAGE) || (f.Characteristics&(IMAGE_FILE_DLL|IMAGE_FILE_SYSTEM)) ||
       !f.NumberOfSections || f.NumberOfSections>96 || f.SizeOfOptionalHeader!=sizeof o ||
       o.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC || o.Subsystem!=IMAGE_SUBSYSTEM_WINDOWS_GUI ||
       o.NumberOfRvaAndSizes!=IMAGE_NUMBEROF_DIRECTORY_ENTRIES ||
       o.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].VirtualAddress ||
       o.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].Size ||
       o.SizeOfHeaders<sections+sizeof(IMAGE_SECTION_HEADER)*f.NumberOfSections ||
       o.SizeOfHeaders>b.size() || !o.AddressOfEntryPoint || o.AddressOfEntryPoint>=o.SizeOfImage)invalid();

    const auto dir=o.DataDirectory[IMAGE_DIRECTORY_ENTRY_RESOURCE];
    if(!dir.VirtualAddress||!dir.Size)invalid();
    Bytes resources;
    bool entry=false;
    std::uint64_t prevEnd=o.SizeOfHeaders;
    for(unsigned i=0;i<f.NumberOfSections;++i){
        auto s=read<IMAGE_SECTION_HEADER>(b,sections+i*sizeof(IMAGE_SECTION_HEADER));
        const std::uint64_t base=s.VirtualAddress,raw=s.PointerToRawData,len=s.SizeOfRawData;
        const std::uint64_t mapped=s.Misc.VirtualSize;
        if(base<prevEnd || !mapped || base+mapped>o.SizeOfImage ||
           (len&&(raw<o.SizeOfHeaders || raw+len>b.size())))invalid();
        prevEnd=base+mapped;
        if(o.AddressOfEntryPoint>=base && o.AddressOfEntryPoint<prevEnd &&
           o.AddressOfEntryPoint-base<len && (s.Characteristics&IMAGE_SCN_MEM_EXECUTE))entry=true;
        if(dir.VirtualAddress>=base && std::uint64_t(dir.VirtualAddress)+dir.Size<=prevEnd &&
           std::uint64_t(dir.VirtualAddress)+dir.Size<=base+len)
            resources=b.subspan(raw+dir.VirtualAddress-base,dir.Size);
    }
    if(!entry || resources.empty())invalid();
    auto child=[&](std::size_t pos,DWORD id,bool directory){
        auto d=read<IMAGE_RESOURCE_DIRECTORY>(resources,pos);
        pos+=sizeof d;
        const unsigned count=unsigned(d.NumberOfNamedEntries)+d.NumberOfIdEntries;
        if(count>(resources.size()-pos)/sizeof(IMAGE_RESOURCE_DIRECTORY_ENTRY))invalid();
        DWORD offset=0;
        for(unsigned i=0;i<count;++i){
            const auto e=read<IMAGE_RESOURCE_DIRECTORY_ENTRY>(resources,pos+i*sizeof(IMAGE_RESOURCE_DIRECTORY_ENTRY));
            if(e.Name!=id)continue;
            if(offset||bool(e.DataIsDirectory)!=directory)invalid();
            offset=e.OffsetToDirectory;
        }
        if(!offset || (offset&3))invalid();
        return offset;
    };
    const auto leaf=child(child(child(0,16,true),1,true),0x0804,false);
    const auto data=read<IMAGE_RESOURCE_DATA_ENTRY>(resources,leaf);
    if(data.OffsetToData<dir.VirtualAddress || data.Size<sizeof(VS_FIXEDFILEINFO) || data.Size>65535)invalid();
    const auto offset=std::size_t(data.OffsetToData-dir.VirtualAddress);
    if(offset>resources.size()||data.Size>resources.size()-offset)invalid();
    auto raw=resources.subspan(offset,data.Size);
    if(read<WORD>(raw,0)!=raw.size()||read<WORD>(raw,2)!=sizeof(VS_FIXEDFILEINFO)||read<WORD>(raw,4))invalid();
    return raw;
}

// The caller holds the file against writes and deletion. Only native version
// metadata is queried. Do not load code, run the candidate, or use an MUI sidecar.
inline void checkVersion(const std::wstring& file,Bytes raw,Version v){
    if(file.empty()||file.find(L'\0')!=std::wstring::npos)identity();
    DWORD unused{};
    const DWORD size=GetFileVersionInfoSizeExW(FILE_VER_GET_NEUTRAL,file.c_str(),&unused);
    if(size<raw.size()||size>1024*1024)identity();
    std::vector<std::uint8_t> buf(size);
    if(!GetFileVersionInfoExW(FILE_VER_GET_NEUTRAL,file.c_str(),0,size,buf.data()) ||
       std::memcmp(raw.data(),buf.data(),raw.size())!=0)identity();
    auto query=[&](const wchar_t* key,std::size_t length,bool text=false){
        void* ptr{}; UINT count{};
        if(!VerQueryValueW(buf.data(),key,&ptr,&count)||!ptr||count!=length)identity();
        const auto at=reinterpret_cast<std::uintptr_t>(ptr)-reinterpret_cast<std::uintptr_t>(buf.data());
        if(at>raw.size()||length*(text?sizeof(wchar_t):1)>raw.size()-at)identity();
        return static_cast<const void*>(ptr);
    };
    VS_FIXEDFILEINFO fixed{};
    std::memcpy(&fixed,query(L"\\",sizeof fixed),sizeof fixed);
    if(fixed.dwSignature!=VS_FFI_SIGNATURE||fixed.dwStrucVersion!=VS_FFI_STRUCVERSION||
       fixed.dwFileOS!=VOS_NT_WINDOWS32||fixed.dwFileType!=VFT_APP||fixed.dwFileSubtype)identity();
    if(v.major>65535||v.minor>65535||v.patch>65535 ||
       fixed.dwFileVersionMS!=((v.major<<16)|v.minor) || fixed.dwFileVersionLS!=(v.patch<<16) ||
       fixed.dwProductVersionMS!=fixed.dwFileVersionMS || fixed.dwProductVersionLS!=fixed.dwFileVersionLS)
        throw Error{L"更新文件版本与发布版本不一致。"};
    constexpr WORD lang[]={0x0804,1200};
    if(std::memcmp(query(L"\\VarFileInfo\\Translation",sizeof lang),lang,sizeof lang)!=0)identity();
    auto field=[&](const wchar_t* key,std::wstring_view wanted){
        const auto name=std::wstring(L"\\StringFileInfo\\080404B0\\")+key;
        auto value=query(name.c_str(),wanted.size()+1,true);
        const auto n=wanted.size()*sizeof(wchar_t);
        auto p=static_cast<const std::uint8_t*>(value);
        if(std::memcmp(p,wanted.data(),n)||p[n]||p[n+1])identity();
    };
    field(L"CompanyName",L"Farewell");
    field(L"FileDescription",L"TaskbarMonitor");
    field(L"OriginalFilename",L"TaskbarMonitor.exe");
    field(L"ProductName",L"TaskbarMonitor");
    field(L"LegalCopyright",L"© Farewell");
    const auto version=versionText(v);
    field(L"FileVersion",version);
    field(L"ProductVersion",version);
}
} // namespace image_detail

inline void verifyImage(const std::wstring& file,std::span<const std::uint8_t> bytes,const Offer& expected){
    if(bytes.empty()||bytes.size()>32u*1024u*1024u||(expected.size&&expected.size!=bytes.size()))
        throw Error{L"更新文件大小不符合要求。"};
    if(expected.sha256.size()!=64||sha256(bytes)!=expected.sha256)
        throw Error{L"更新文件 SHA-256 校验失败。"};
    image_detail::checkVersion(file,image_detail::versionResource(bytes),expected.version);
}
} // namespace tb::update
