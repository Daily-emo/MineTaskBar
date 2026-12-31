#include "../src/storage/settings.hpp"
#include <cstdio>
#include <filesystem>
namespace fs=std::filesystem;
static int checks{};static void check(bool ok,int n){++checks;if(!ok){std::fprintf(stderr,"FAIL line %d, error=%lu\n",n,GetLastError());std::exit(1);}}
#define TEST(e) check(!!(e),__LINE__)
static std::string utf(std::wstring s){std::string o("\xff\xfe",2);o.append((const char*)s.data(),s.size()*2);return o;}
static void put(const std::wstring&p,const std::string&s){tb::storageio::Handle h(CreateFileW(p.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr));TEST(h&&tb::journal::exactWrite(h.value,s));}
static std::string raw(const std::wstring&p){std::string s;bool ex;TEST(tb::ini_detail::readFile(p,s,ex)&&ex);return s;}
static bool absent(const std::wstring&p){return GetFileAttributesW(p.c_str())==INVALID_FILE_ATTRIBUTES&&GetLastError()==ERROR_FILE_NOT_FOUND;}
static void thermalIni(const std::wstring& dir,const std::wstring& ini,
                       const std::wstring& normal,const std::wstring& external){
    using Kind=tb::EpisodeKind;
    const std::vector<tb::Episode> first{
        {1700000100,92.5,std::nullopt,Kind::HighTemperature},
        {1700000000,74.,26.25,Kind::CoreSpread}
    };
    auto latest=first;
    latest.insert(latest.begin(),tb::Episode{1700000200,97.,19.,Kind::HighTemperature});
    auto onlyIni=[&]{
        unsigned files=0;
        for(const auto& entry:fs::directory_iterator(dir)){
            TEST(entry.path().filename()==L"TaskbarMonitor.ini" && entry.is_regular_file());
            ++files;
        }
        TEST(files==1);
    };
    auto text=[&]{
        std::wstring content;
        TEST(tb::ini_detail::decode(raw(ini),content));
        return content;
    };
    TEST(fs::is_empty(dir));
    tb::Settings prefs(dir),thermal(dir);
    TEST(!thermal.thermalReadFailed&&thermal.savedThermals.empty());
    TEST(thermal.saveThermal({})&&fs::is_empty(dir));
    TEST(thermal.saveThermal(first));
    onlyIni();
    const auto firstBytes=raw(ini);
    auto reloaded=tb::Settings(dir);
    TEST(!reloaded.thermalReadFailed&&reloaded.savedThermals==first);
    TEST(reloaded.period==400&&reloaded.hardwareMonitor&&reloaded.target==normal);
    TEST(text().find(L"[TemperatureHistory]")!=std::wstring::npos);
    TEST(text().find(L"Event1=1700000100,92500,-,High")!=std::wstring::npos);
    TEST(text().find(L"Event2=1700000000,74000,26250,Spread")!=std::wstring::npos);
    TEST(thermal.saveThermal({})&&raw(ini)==firstBytes);
    TEST(prefs.save(400,normal,true)&&raw(ini)==firstBytes);

    // Both writers were constructed before the file existed. Neither owns a
    // complete snapshot of the other writer's section when it is time to save.
    const std::wstring foreign=L"; 自定义配置\r\n[Other]\r\nEvent1=keep\r\nRefreshMs=7\r\n";
    put(ini,utf(foreign+text()+L"CustomThermalKey=keep\r\n"));
    TEST(prefs.save(750,external,false));
    TEST(tb::Settings(dir).savedThermals==first);
    const auto before=raw(ini);
    TEST(thermal.saveThermal(latest));
    const auto after=raw(ini);
    TEST(before!=after);
    auto combined=tb::Settings(dir);
    TEST(combined.period==750&&!combined.hardwareMonitor&&combined.target==external);
    TEST(!combined.thermalReadFailed&&combined.savedThermals==latest);
    TEST(text().starts_with(foreign)&&text().find(L"CustomThermalKey=keep")!=std::wstring::npos);
    onlyIni();

    // Replay a durable changeset for the thermal section and check the
    // ordinary keys survive before returning all three settings to defaults.
    put(ini,before);
    put(ini+L".redo",tb::journal::pack(before,true,after));
    auto recovered=tb::Settings(dir);
    TEST(!recovered.thermalReadFailed&&recovered.savedThermals==latest&&raw(ini)==after);
    TEST(recovered.period==750&&!recovered.hardwareMonitor&&recovered.target==external);
    onlyIni();
    TEST(prefs.save(400,normal,true));
    auto defaults=tb::Settings(dir);
    TEST(defaults.period==400&&defaults.hardwareMonitor&&defaults.target==normal);
    TEST(!defaults.thermalReadFailed&&defaults.savedThermals==latest);
    TEST(text().starts_with(foreign)&&text().find(L"CustomThermalKey=keep")!=std::wstring::npos);

    const auto safe=raw(ini);
    TEST(SetFileAttributesW(ini.c_str(),FILE_ATTRIBUTE_READONLY));
    TEST(!thermal.saveThermal(first)&&raw(ini)==safe);
    TEST(SetFileAttributesW(ini.c_str(),FILE_ATTRIBUTE_NORMAL));
    TEST(tb::Settings(dir).savedThermals==latest);
    {
        tb::storageio::Handle busy(CreateFileW(ini.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
        TEST(bool(busy));
        tb::Settings blocked(dir);
        TEST(blocked.thermalReadFailed&&blocked.savedThermals.empty()&&!blocked.saveThermal(first));
        TEST(!thermal.saveThermal(first));
    }
    TEST(raw(ini)==safe);
    onlyIni();
    const auto damaged=utf(foreign+L"[TaskbarMonitor]\r\nRefreshMs=500\r\n[TemperatureHistory]\r\n"
                              L"Event1=1700000200,97000,19000,High\r\nEvent2=corrupt\r\n");
    put(ini,damaged);
    tb::Settings bad(dir);
    TEST(bad.period==500&&bad.thermalReadFailed&&bad.savedThermals.empty());
    TEST(!bad.saveThermal(first)&&raw(ini)==damaged);
    TEST(!thermal.saveThermal(latest)&&raw(ini)==damaged); // a stale writer also rechecks the file
    onlyIni();
    TEST(DeleteFileW(ini.c_str())&&fs::is_empty(dir));
    std::puts("PASS thermal INI only: round trip, stale writers, defaults, unrelated keys, redo, corruption and locks");
}
int wmain(int argc,wchar_t**argv){TEST(argc==2);auto dir=std::wstring(argv[1]);TEST(CreateDirectoryW(dir.c_str(),nullptr));std::wstring ini=dir+L"\\TaskbarMonitor.ini",redo=ini+L".redo",normal=L"RamCleaner.exe";std::wstring external=L"D:\\扩展 程序\\tools.exe";
 for(int locked:{0,1}){
  tb::storageio::Handle lock(locked?CreateFileW(dir.c_str(),FILE_LIST_DIRECTORY,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr):INVALID_HANDLE_VALUE);TEST(!locked||bool(lock));
  tb::Settings startup(dir);TEST(startup.period==400&&startup.hardwareMonitor&&startup.target==normal&&absent(ini));
  auto save=[&](unsigned n,const std::wstring&t,bool hw){auto copy=startup;return copy.save(n,t,hw);}; // original asynchronous capture pattern
  auto defaults=[&](const tb::Settings& s){return s.period==400&&s.hardwareMonitor&&s.target==normal;};
  TEST(defaults(tb::Settings(L""))&&defaults(tb::Settings(dir+L"\\no-such-dir")));
  // Loading is read-only. A normal save removes obsolete keys in this section
  // only, preserving similarly named keys, comments and foreign sections.
  const std::wstring head=L"[Other]\nUpdateMode=foreign\n[TaskbarMonitor]\n";
  const std::wstring keys=L"RefreshMs=500\nCpuSource=SystemTotal\nDoubleClickPath="+external+L"\n";
  const std::wstring tail=L"; UpdateMode=comment\nUpdateModeExtra=keep\nCustomKey=abc\n[User]\nUpdateMode=keep\n";
  const auto legacy=utf(head+L" UpdateMode = unused\n"+keys+L"updatemode='ignored'\n"+tail);
  put(ini,legacy);
  tb::Settings restored(dir);
  TEST(restored.period==500&&!restored.hardwareMonitor&&restored.target==external&&raw(ini)==legacy);
  TEST(restored.save(restored.period,restored.target));
  TEST(raw(ini)==utf(head+keys+tail)&&absent(redo));
  TEST(restored.save(400,normal,true)&&raw(ini)==utf(head+tail));
  TEST(DeleteFileW(ini.c_str()));
  put(ini,"[taskbarmonitor]\nUpdateMode=obsolete\n");
  TEST(defaults(tb::Settings(dir))&&!absent(ini));
  TEST(save(400,normal,true)&&absent(ini)&&absent(redo));

  // Keep the first occurrence of each supported key, including quoted values.
  put(ini,"[TaskbarMonitor]\nRefreshMs='250'\nrefreshms=750\nCpuSource=\"SystemTotal\"\nCpuSource=HardwareMonitor\n");
  tb::Settings duplicate(dir);
  TEST(duplicate.period==250&&!duplicate.hardwareMonitor&&duplicate.target==normal);
  TEST(duplicate.save(400,normal,true)&&absent(ini));
  for(const auto& bad:std::vector<std::string>{
      "", "incomplete", "[TaskbarMonitor", "RefreshMs=750\n", "[TaskbarMonitor]\nRefreshMs\n",
      "[TaskbarMonitor]\nRefreshMs=bad\n","[TaskbarMonitor]\nCpuSource=broken\n",
      std::string("\xef\xbb\xbf[TaskbarMonitor]\nKey=\xc0\x80"),
      std::string("\xff\xfe\x00",3),utf(L"[TaskbarMonitor]\nKey="+std::wstring(1,wchar_t(0xd800))),
      std::string("[TaskbarMonitor]\n")+char(0)+"RefreshMs=250\n"}){
      put(ini,bad);
      TEST(defaults(tb::Settings(dir))&&raw(ini)==bad);
      if(!tb::ini_detail::valid(bad))TEST(!save(500,normal,true)&&raw(ini)==bad&&absent(redo));
      TEST(DeleteFileW(ini.c_str()));
  }
  put(ini,"[TaskbarMonitor]\nRefreshMs=750\n");
  {
      tb::storageio::Handle exclusive(CreateFileW(ini.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
      TEST(bool(exclusive));
      TEST(defaults(tb::Settings(dir))&&!save(500,normal,true));
  }
  TEST(tb::Settings(dir).period==750&&absent(redo));
  TEST(DeleteFileW(ini.c_str()));
  put(redo,"not a valid transaction");
  TEST(defaults(tb::Settings(dir))&&absent(ini)&&!absent(redo));
  TEST(!save(500,normal,true)&&absent(ini)&&raw(redo)=="not a valid transaction");
  TEST(DeleteFileW(redo.c_str()));
  TEST(save(400,normal,true)&&absent(ini));TEST(save(250,normal,true));TEST(raw(ini)==utf(L"[TaskbarMonitor]\r\nRefreshMs=250\r\n"));
  TEST(save(250,external,false));auto rr=tb::Settings(dir);TEST(rr.period==250&&!rr.hardwareMonitor&&rr.target==external);
  TEST(save(400,external,false));auto tmp=raw(ini);TEST(tmp==utf(L"[TaskbarMonitor]\r\nCpuSource=SystemTotal\r\nDoubleClickPath="+external+L"\r\n"));
  TEST(save(400,normal,true));TEST(absent(ini)&&absent(redo));
  std::string keep="; keep this comment\n[Other]\nRefreshMs=9876\nUnknown=yes\n[TaskbarMonitor]\nCustomKey=abc\n";
  put(ini,keep);TEST(save(750,external,false));TEST(tb::Settings(dir).period==750);
  TEST(save(400,normal,true));std::wstring kept;TEST(tb::ini_detail::decode(raw(ini),kept));TEST(kept==std::wstring(keep.begin(),keep.end()));TEST(absent(redo));
  auto saved=raw(ini);TEST(SetFileAttributesW(ini.c_str(),FILE_ATTRIBUTE_READONLY));TEST(!save(500,normal,true));TEST(raw(ini)==saved);TEST(SetFileAttributesW(ini.c_str(),FILE_ATTRIBUTE_NORMAL));TEST(DeleteFileW(ini.c_str()));
  TEST(save(1000,normal,false));auto old=raw(ini);auto next=utf(L"[TaskbarMonitor]\r\nRefreshMs=200\r\n");
  put(redo,tb::journal::pack(old,true,next));auto interrupted=old;interrupted.replace(0,17,next,0,17);put(ini,interrupted);
  auto restart=tb::Settings(dir);TEST(restart.period==200&&restart.hardwareMonitor&&restart.target==normal&&absent(redo));TEST(raw(ini)==next);
  const auto pending=utf(L"[TaskbarMonitor]\r\nRefreshMs=750\r\nCpuSource=SystemTotal\r\n");
  put(redo,tb::journal::pack(next,true,pending));
  tb::Settings recovered(dir);
  TEST(recovered.period==750&&!recovered.hardwareMonitor&&raw(ini)==pending&&absent(redo));
  auto modified=utf(L"[User]\r\nDoNotReplace=1\r\n");put(redo,tb::journal::pack(pending,true,old));put(ini,modified);tb::Settings conflict(dir);
  TEST(defaults(conflict)&&raw(ini)==modified&&!absent(redo));TEST(!save(750,normal,false)&&raw(ini)==modified);TEST(DeleteFileW(redo.c_str()));TEST(DeleteFileW(ini.c_str()));
  put(ini,std::string("\xff\xfe\x00",3));TEST(!save(500,normal,true)&&raw(ini)==std::string("\xff\xfe\x00",3));TEST(DeleteFileW(ini.c_str()));
  TEST(save(500,normal,true));TEST(!save(333,normal,true));TEST(!save(400,L"evil\nOther=1",false));TEST(tb::Settings(dir).period==500);TEST(save(400,normal,true));
  TEST(absent(ini)&&absent(redo)&&absent(ini+L".txn"));TEST(fs::is_empty(dir));
  thermalIni(dir,ini,normal,external);
  std::printf("PASS %s NTFS, defaults, obsolete key cleanup, restart, bad/locked INI, redo and conflict\n",locked?"locked-parent":"ordinary");
 }
 std::printf("%d assertions passed\n",checks);return 0;
}
