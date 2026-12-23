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
int wmain(int argc,wchar_t**argv){TEST(argc==2);auto dir=std::wstring(argv[1]);TEST(CreateDirectoryW(dir.c_str(),nullptr));std::wstring ini=dir+L"\\TaskbarMonitor.ini",redo=ini+L".redo",normal=L"RamCleaner.exe";std::wstring external=L"D:\\扩展 程序\\tools.exe";
 for(int locked:{0,1}){
  tb::storageio::Handle lock(locked?CreateFileW(dir.c_str(),FILE_LIST_DIRECTORY,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr):INVALID_HANDLE_VALUE);TEST(!locked||bool(lock));
  tb::Settings startup(dir);TEST(startup.period==400&&startup.hardwareMonitor&&startup.target==normal&&absent(ini));
  auto save=[&](unsigned n,const std::wstring&t,bool hw){auto copy=startup;return copy.save(n,t,hw);}; // original asynchronous capture pattern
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
  auto modified=utf(L"[User]\r\nDoNotReplace=1\r\n");put(redo,tb::journal::pack(next,true,old));put(ini,modified);tb::Settings conflict(dir);TEST(raw(ini)==modified&&!absent(redo));TEST(!save(750,normal,false)&&raw(ini)==modified);TEST(DeleteFileW(redo.c_str()));TEST(DeleteFileW(ini.c_str()));
  put(ini,std::string("\xff\xfe\x00",3));TEST(!save(500,normal,true)&&raw(ini)==std::string("\xff\xfe\x00",3));TEST(DeleteFileW(ini.c_str()));
  TEST(save(500,normal,true));TEST(!save(333,normal,true));TEST(!save(400,L"evil\nOther=1",false));TEST(tb::Settings(dir).period==500);TEST(save(400,normal,true));
  TEST(absent(ini)&&absent(redo)&&absent(ini+L".txn"));TEST(fs::is_empty(dir));
  std::printf("PASS %s NTFS, restart + 3 fields, default/delete, unknown content, access denied, redo, conflict\n",locked?"locked-parent":"ordinary");
 }
 std::printf("%d assertions passed\n",checks);return 0;
}