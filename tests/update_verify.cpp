#include "../src/update/verify.hpp"
#include "../src/update/github.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

using namespace tb::update;
using Image=std::vector<std::uint8_t>;
static unsigned checks;
#define expect(v) do{if(!(v)){std::fprintf(stderr,"FAIL update verification line %d: %s (Win32 %lu)\n",__LINE__,#v,GetLastError());std::exit(1);} ++checks;}while(0)

int wmain(int argc,wchar_t** argv){
    if(argc!=3&&argc!=4)return 10;
    const auto version=parseVersion(argv[2]);
    if(!version)return 11;
    expect(*version==current && versionText(*version)==argv[2]);
    expect(!parseVersion(versionText(*version)+L".0"));
    const std::wstring file=argv[1];
    HANDLE handle=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    expect(handle!=INVALID_HANDLE_VALUE);
    LARGE_INTEGER length{};
    expect(GetFileSizeEx(handle,&length)&&length.QuadPart>0&&length.QuadPart<=32*1024*1024);
    Image image(static_cast<size_t>(length.QuadPart));DWORD got{};
    expect(ReadFile(handle,image.data(),DWORD(image.size()),&got,nullptr)&&got==image.size());
    const Offer offer{*version,image.size(),sha256(image)};
    auto accepts=[&](std::span<const std::uint8_t> bytes,const Offer& candidate){
        try{verifyImage(file,bytes,candidate);return true;}
        catch(const Error& e){if(e.message.empty())std::exit(2);return false;}
    };
    expect(accepts(image,offer));
    if(argc==4){
        // Parse exactly the bytes a publisher will put in the tag. A successful
        // local compile alone cannot detect a broken client/manifest contract.
        HANDLE catalog=CreateFileW(argv[3],GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        expect(catalog!=INVALID_HANDLE_VALUE);
        LARGE_INTEGER n{};
        expect(GetFileSizeEx(catalog,&n)&&n.QuadPart>0&&n.QuadPart<=github::MaxManifest);
        std::string text(size_t(n.QuadPart),'\0');
        DWORD count{};
        expect(ReadFile(catalog,text.data(),DWORD(text.size()),&count,nullptr)&&count==text.size());
        expect(CloseHandle(catalog));
        const auto published=github::parseManifest(*version,text);
        expect(published.version==offer.version&&published.size==image.size());
        expect(!published.notes.empty()&&published.sha256==offer.sha256);
        expect(accepts(image,published));
    }
    auto test=offer;test.size=0;expect(accepts(image,test));
    expect(!accepts({},test));
    expect(!accepts(Image(32*1024*1024+1),test));
    test=offer;++test.size;expect(!accepts(image,test));
    test=offer;test.sha256[0]=test.sha256[0]==L'a'?L'b':L'a';expect(!accepts(image,test));
    test.sha256.clear();expect(!accepts(image,test));
    test=offer;++test.version.patch;expect(!accepts(image,test));
    test=offer;++test.version.minor;expect(!accepts(image,test));
    test=offer;test.version.patch=65536;expect(!accepts(image,test));
    test=offer;test.version.minor=65536;expect(!accepts(image,test));
    test=offer;++test.version.major;expect(!accepts(image,test));

    // Supply fresh hashes for each damaged image to exercise the format checks.
    auto rejects=[&](const Image& data){
        expect(!accepts(data,Offer{offer.version,data.size(),sha256(data)}));
    };
    auto alter=[&](size_t pos,auto value){
        auto data=image;
        expect(pos+sizeof(value)<=data.size());
        std::memcpy(data.data()+pos,&value,sizeof value);
        rejects(data);
    };
    auto dos=image_detail::read<IMAGE_DOS_HEADER>(image,0);
    const auto pe=std::size_t(dos.e_lfanew);
    const auto opt=pe+offsetof(IMAGE_NT_HEADERS64,OptionalHeader);
    const auto coff=pe+offsetof(IMAGE_NT_HEADERS64,FileHeader);
    alter(0,WORD(0));alter(offsetof(IMAGE_DOS_HEADER,e_lfanew),LONG(-1));alter(pe,DWORD(0));
    alter(coff+offsetof(IMAGE_FILE_HEADER,Machine),WORD(IMAGE_FILE_MACHINE_I386));
    alter(coff+offsetof(IMAGE_FILE_HEADER,Characteristics),WORD(IMAGE_FILE_EXECUTABLE_IMAGE|IMAGE_FILE_DLL));
    alter(coff+offsetof(IMAGE_FILE_HEADER,NumberOfSections),WORD(0));
    alter(opt+offsetof(IMAGE_OPTIONAL_HEADER64,Magic),WORD(IMAGE_NT_OPTIONAL_HDR32_MAGIC));
    alter(opt+offsetof(IMAGE_OPTIONAL_HEADER64,Subsystem),WORD(IMAGE_SUBSYSTEM_WINDOWS_CUI));
    alter(opt+offsetof(IMAGE_OPTIONAL_HEADER64,AddressOfEntryPoint),DWORD(0));
    alter(opt+offsetof(IMAGE_OPTIONAL_HEADER64,DataDirectory)+sizeof(IMAGE_DATA_DIRECTORY)*IMAGE_DIRECTORY_ENTRY_RESOURCE,DWORD(0));
    alter(opt+offsetof(IMAGE_OPTIONAL_HEADER64,DataDirectory)+sizeof(IMAGE_DATA_DIRECTORY)*IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR,DWORD(1));
    rejects(Image(image.begin(),image.begin()+60));
    rejects(Image(image.begin(),image.end()-1));

    const auto raw=image_detail::versionResource(image);
    const auto start=std::size_t(raw.data()-image.data());
    alter(start,WORD(0));
    const auto fixed=image_detail::read<VS_FIXEDFILEINFO>(raw,40);
    expect(fixed.dwFileVersionLS==DWORD(version->patch<<16));
    expect(fixed.dwProductVersionLS==fixed.dwFileVersionLS);
    const auto fileLS=start+40+offsetof(VS_FIXEDFILEINFO,dwFileVersionLS);
    const auto productLS=start+40+offsetof(VS_FIXEDFILEINFO,dwProductVersionLS);
    const auto nonzero=fixed.dwFileVersionLS|DWORD(1);
    alter(fileLS,nonzero);
    alter(productLS,nonzero);
    auto retired=image;
    std::memcpy(retired.data()+fileLS,&nonzero,sizeof(nonzero));
    std::memcpy(retired.data()+productLS,&nonzero,sizeof(nonzero));
    rejects(retired);
    const wchar_t company[]=L"Farewell";
    const auto bytes=reinterpret_cast<const std::uint8_t*>(company);
    const auto found=std::search(raw.begin(),raw.end(),bytes,bytes+sizeof company);
    expect(found!=raw.end());
    alter(start+std::size_t(found-raw.begin()),WORD(L'X'));
    expect(CloseHandle(handle));
    std::printf("PASS %u image integrity, x64 GUI, version and identity checks. No candidate executed.\n",checks);
    return 0;
}
