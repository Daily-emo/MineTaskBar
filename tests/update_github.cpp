#include "../src/update/github.hpp"
#include <cstdio>
#include <cwchar>

namespace {
using namespace tb::update;
namespace gh = tb::update::github;
unsigned checks{}, errors{};
void check(bool ok, const char* name) {
    ++checks;
    if (!ok) { ++errors; std::fprintf(stderr,"FAIL %s\n",name); }
}
template<class F> void rejected(F f, const char* name) {
    bool refused=false;
    try { f(); }
    catch (const Error& e) { refused=!e.message.empty(); }
    check(refused,name);
}

void offline() {
    constexpr Version baseline{1,0,0};
    check(versionText(baseline)==L"1.0.0" && parseVersion(L"1.0.0")==baseline,"canonical version");
    check(currentVersion()==versionText(current) && parseVersion(currentVersion())==current,"version round trip");
    check(!parseVersion(currentVersion()+L".0"),"PE padding never belongs in a public version");
    check(parseVersion(L"65535.65535.65535")==Version{65535,65535,65535} &&
          parseVersion(L"0.0.0")==Version{},"three-field bounds");
    for (auto bad : {L"",L"1",L"1.0",L"1.0.",L"1.0.00",L"1.0.-1",L"1.0.65536",L"1.1.2.6",
                     L"1.0.0.0",L"1.0.0.1",L"1.0.0.1.2",L"v1.0.0",L"65536.0.0",L"1.65536.0",
                     L"1.0.0 ",L"1.0.0\n",L"1.0.２",L"1.0.0+1",L"1.0.0 (构建 2)"})
        check(!parseVersion(bad),"invalid version");
    check(Version{1,0,1}>baseline && Version{1,1,0}>Version{1,0,65535},"patch and minor updates");
    check(!(baseline>baseline) && !(Version{0,65535,65535}>baseline),"equal and older versions");
    const std::wstring tag=L"/Daily-emo/MineTaskBar/releases/tag/v";
    check(gh::releaseVersion(L"https://github.com"+tag+L"1.10.2")==Version{1,10,2},"canonical location");
    check(gh::releaseVersion(tag+L"10.0.10")==Version{10,0,10},"relative location");
    check(Version{1,10,0}>Version{1,9,9},"numeric version ordering");
    for (auto bad : {L"",L"1.2",L"v1.2.3",L"1.2.3.4",L"1.0.0.0",L"1.1.2.6",L"1.1.1-rc.1",L"01.2.3",L"1.2.65536",
                     L"1.2.3?url=other",L"1.2.3/extra",L"1.2.3#fragment",L"1.2.%33"})
        rejected([&]{ gh::releaseVersion(tag+bad); },"invalid tag");
    for (auto origin : {L"http://github.com",L"https://github.com.evil.invalid",L"https://github.com@evil.invalid",
                        L"//github.com",L"https://github.com:444",L"https://github.com/other"})
        rejected([&]{ gh::releaseVersion(origin+tag+L"1.1.1"); },"noncanonical repository");

    const std::string hash(64,'a'), other(64,'b'), exe=hash+"  TaskbarMonitor.exe";
    auto parse=[](std::string_view body){return gh::parseManifest({1,0,1},body);};
    check(parse(other+"  resources/HAWK.sys\r\n"+exe+"\r\n").sha256==std::wstring(64,L'a'),
          "exact file in CRLF manifest");
    auto legacy=parse(exe);
    check(legacy.sha256==std::wstring(64,L'a') && !legacy.size && legacy.version==Version{1,0,1} &&
          legacy.notes.empty(),"legacy defaults without final newline");
    check(parse(exe+"\n"+other+"  resources/icon.ico\n").sha256==std::wstring(64,L'a'),"LF manifest");
    for (auto bad : std::vector<std::string>{"",exe+".zip",exe+"\n"+exe,exe+"\n"+other+"  TaskbarMonitor.exe",
             hash+"  sub/TaskbarMonitor.exe",hash+" TaskbarMonitor.exe",hash+"  taskbarmonitor.exe",
             "F"+exe.substr(1),"g"+exe.substr(1),exe.substr(1),exe+'\0'+"suffix",exe+"\rtest",
             std::string(gh::MaxManifest+1,'x')})
        rejected([&]{parse(bad);},"missing, malformed, duplicate or oversized checksum");
    const auto prefix=exe+"\n";
    const auto optimal=parse(prefix+"# size=123456\r\n# notes=优化历史流量统计。\r\n");
    check(optimal.version==Version{1,0,1} && optimal.version>baseline && optimal.size==123456 &&
          optimal.notes==L"优化历史流量统计。" && optimal.sha256==legacy.sha256,"UTF-8 release fields");
    auto largest=parse(prefix+"# size=33554432\n# notes="+std::string(160,'x'));
    check(largest.version==legacy.version && largest.size==gh::MaxImage && largest.notes.size()==160,
          "inclusive metadata limits");
    auto smallest=parse(prefix+"# size=1");
    check(smallest.version==legacy.version && smallest.size==1 && smallest.notes.empty(),"minimum size");
    check(parse(prefix+"# notes=更新").size==0 && gh::parseManifest(current,exe).version==current,
          "optional metadata preserves tag version");
    check(parse(prefix+"# notes="+std::string(158,'a')+"\xf0\x9f\x98\x80").notes.size()==160,
          "UTF-16 surrogate pair");
    rejected([&]{gh::parseManifest({1,0,65536},exe);},"reject overflowing version");
    rejected([&]{parse("# size=1\n"+exe);},"metadata before checksums");
    rejected([&]{parse(prefix+"# size=1\n"+other+"  resources/HAWK.sys");},"checksum after metadata");
    rejected([&]{parse(prefix+"# build=6\r\n# size=980480\r\n# notes=旧版说明\r\n");},"reject old release manifest");
    for (auto bad : {"# build=","# build=0","# build=1","# build=65535","# build=65536","# build=002","# build=2.0","# build=+2",
                     "# build= 2","# build=2 ","# build=3\n# build=4","# BUILD=9","#build=9","# build =2",
                     "# size=0","# size=001","# size=33554433","# size=18446744073709551617",
                     "# size=2\n# size=2","# size=2\n# build=3","# size=-2","# size=2\n# unknown=4",
                     "# notes=","# notes=  ","# notes=line1\rline2","# notes=test\r","# notes=a\nb",
                     "# notes=a\n# build=2","# notes=a\n# notes=b","# notes=tab\t","# notes=\xc0\xaf",
                     "# notes=\xed\xa0\x80","# notes=\xc2\x85","# notes=\xe2\x80\xa8","# notes=\xe2\x80\xa9",
                     "# notes=\xe2\x80\xae","# notes=\xe2\x81\xa6"})
        rejected([&]{parse(prefix+bad);},"bad, duplicated, reordered or unsafe release field");
    rejected([&]{parse(prefix+"# notes=a"+'\0'+"b");},"embedded null");
    rejected([&]{parse(prefix+"# notes="+std::string(161,'x'));},"notes over 160 UTF-16 units");
    rejected([&]{parse(prefix+"# notes="+std::string(159,'x')+"\xf0\x9f\x98\x80");},"oversized pair");

    const std::wstring path=L"/github-production-release-asset/123456/abcdef-1234?sig=a%2Fb%3D&se=2026";
    auto t=gh::assetTarget(L"https://release-assets.githubusercontent.com"+path);
    check(t.host==L"release-assets.githubusercontent.com" && t.path==path,"preserve signed query");
    check(gh::assetTarget(L"https://objects.githubusercontent.com"+path).path==path,"GitHub object host");
    for (auto origin : {L"http://release-assets.githubusercontent.com",L"https://github.com",L"https://evil.invalid",
                        L"https://release-assets.githubusercontent.com:444",L"https://objects.githubusercontent.com@evil.invalid",
                        L"https://objects.githubusercontent.com.evil.invalid",L"//objects.githubusercontent.com",
                        L"https://objects.githubusercontent.com/github-production-release-asset/../other",
                        L"https://objects.githubusercontent.com/github-production-release-asset/%2e%2e",
                        L"https://objects.githubusercontent.com/wrong"})
        rejected([&]{gh::assetTarget(origin+path);},"untrusted redirect");
    for (auto suffix : {L"\\data",L"#x",L"\r\nX-Test: 1",L" a"})
        rejected([&]{gh::assetTarget(L"https://release-assets.githubusercontent.com"+path+suffix);},"unsafe URL");
    check(gh::checkedLength(L"33554432",gh::MaxImage)==gh::MaxImage,"32 MiB inclusive");
    for (auto bad : {L"",L"0",L"-1",L"1.5",L" 10",L"10,20",L"33554433",L"18446744073709551616"})
        rejected([&]{gh::checkedLength(bad,gh::MaxImage);},"invalid content length");
    Job stopped; stopped.cancelled=true;
    const Offer offer{{1,1,1},0,std::wstring(64,L'a')};
    rejected([&]{latestVersion(stopped);},"cancel before query");
    rejected([&]{download(offer,stopped);},"cancel before download");
    rejected([&]{gh::remainingCheck(stopped,stopped.checkDeadline);},"cancel wins over deadline");
    Job timed(1000);
    check(timed.checkDeadline==6000&&gh::remainingCheck(timed,1000)==5000,"five seconds from click");
    check(gh::remainingCheck(timed,4900)==1100&&gh::remainingCheck(timed,5999)==1,
          "lookup operations share only the check budget");
    rejected([&]{gh::remainingCheck(timed,6000);},"time limit");
    rejected([&]{gh::remainingCheck(timed,6001);},"past deadline");
    check(checkDeadlineFrom(UINT64_MAX-100)==UINT64_MAX,"deadline cannot wrap");
    for(const auto kind:{gh::Kind::Manifest,gh::Kind::Image}){
        check(gh::operationTimeout(timed,kind,5999)==transferIoTimeoutMs,"transfer gets a full fresh timeout");
        check(gh::operationTimeout(timed,kind,6000)==transferIoTimeoutMs,"expired lookup does not abort a download");
        check(gh::operationTimeout(timed,kind,600000)==transferIoTimeoutMs,"no total timeout on long active transfers");
        rejected([&]{gh::operationTimeout(stopped,kind,1000);},"a transfer can still be cancelled");
    }
    check(gh::operationTimeout(timed,gh::Kind::Latest,5999)==1,"lookup bound retained");
    rejected([&]{gh::operationTimeout(timed,gh::Kind::Latest,6000);},"late lookup rejected");
    rejected([&]{releaseManifest(offer.version,stopped);},"cancelled before loading the manifest");
    check(transferIoTimeoutMs>checkBudgetMs,"independent stalled I/O timeout");
    Job job;
    rejected([&]{download({offer.version,gh::MaxImage+1,offer.sha256},job);},"reject oversized offer before I/O");
    rejected([&]{download({offer.version,0,L""},job);},"reject unverified offer before I/O");
}
}

int main(int argc,char** argv) {
    const bool delayed=argc==2 && std::string_view(argv[1])=="--live-slow";
    const bool live=delayed||(argc==2 && std::string_view(argv[1])=="--live");
    if (argc!=1 && !live) return 2;
    try {
        offline();
        std::printf("GitHub offline checks: %u, failures: %u\n",checks,errors);
        if (errors) return 1;
        if (live) {
            // Explicit transport diagnostics always verify a published attachment
            // in memory. The application stops at the tag unless a newer version exists.
            const auto start=GetTickCount64();
            Job job(start);
            const auto tag=latestVersion(job);
            std::printf("Version lookup completed in %llu ms.\n",GetTickCount64()-start);
            if(delayed)Sleep(5500);
            const auto offer=releaseManifest(tag,job);
            std::printf("Latest v%ls, size %llu, notes %zu UTF-16 units, SHA-256 %ls\n",
                        versionText(offer.version).c_str(),
                        static_cast<unsigned long long>(offer.size),offer.notes.size(),offer.sha256.c_str());
            const auto image=download(offer,job);
            const auto elapsed=GetTickCount64()-start;
            std::printf("Elapsed: %llu ms, including simulated delay: %d ms.\n",elapsed,delayed?5500:0);
            if(delayed && elapsed<=checkBudgetMs)return 1;
            auto hash=sha256(image);
            if (job.percent.load()!=100 || hash!=offer.sha256 || (offer.size && offer.size!=image.size())) return 1;
            std::printf("Verified %zu bytes in memory, SHA-256 %ls. No file written or executed.\n",
                        image.size(),hash.c_str());
        }
        return 0;
    } catch(const Error& e) {
        char message[1024]{};
        int n=WideCharToMultiByte(CP_UTF8,0,e.message.c_str(),-1,message,sizeof(message),nullptr,nullptr);
        std::fprintf(stderr,"Update failed: %s\n",n ? message : "unknown error");
        return 1;
    }
}
