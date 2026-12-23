#include "storage/ledger.hpp"
#include <cstdio>
#include <cstdlib>
#define expect(x) do{if(!(x)){fprintf(stderr,"FAIL line %d: %s (win32 %lu)\n",__LINE__,#x,GetLastError());exit(1);} ++checks;}while(0)
int checks{};
using namespace tb;
std::string text(const std::wstring& p){std::string s;expect(storageio::read(p,s)==storageio::Read::Ok);return s;}
void write(const std::wstring&p,const std::string& b){storageio::Handle h(CreateFileW(p.c_str(),GENERIC_WRITE,0,0,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,0));expect(h&&journal::writeHandle(h.value,b));}
int wmain(int argc,wchar_t**argv){
 if(argc!=2)return 10;std::wstring dir=argv[1];expect(CreateDirectoryW(dir.c_str(),nullptr));
 auto path=dir+L"\\history_traffic.dat";auto j=path+L".redo";auto bak=path+L".bak";
 const unsigned d=20261222;Rows old={{d,{100,200}}},next={{d,{100000000,200000}}};const std::string a=encode(old),b=encode(next);
 write(path,a);write(bak,a);
 storageio::Handle directory(CreateFileW(dir.c_str(),FILE_LIST_DIRECTORY,FILE_SHARE_READ,0,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,0));expect(directory);
 { Ledger l(path);expect(l.load());l.add(d,{600000,399999});expect(l.flush(false)&&text(path)==a);l.add(d,{0,1});expect(l.flush(false)&&!l.dirty);
   Rows disk;expect(decode(text(path),disk)&&disk[d].up==600100&&disk[d].down==400200);l.add(d,{22,33});
   expect(l.flush(true));Ledger reopen(path);expect(reopen.load()&&reopen.rows[d].up==600122&&reopen.rows[d].down==400233); }
 expect(GetFileAttributesW(j.c_str())==INVALID_FILE_ATTRIBUTES&&text(bak)==a);
 // Process interruption at successive boundaries (injected on-disk crash states).
 const size_t offsets[]={0,8,16,a.size()/2,a.size(),b.size()};
 for(auto off:offsets){write(path,a);write(j,journal::pack(a,true,b));
   auto partial=a;partial.replace(0,std::min(off,partial.size()),b.substr(0,off));write(path,partial);
   Ledger r(path);expect(r.load());expect(r.rows[d].up==100000000&&r.rows[d].down==200000&&text(path)==b);
   expect(GetFileAttributesW(j.c_str())==INVALID_FILE_ATTRIBUTES);}
 write(path,a);write(j,"TB-RDO/1");{Ledger r(path);expect(r.load()&&text(path)==a);}
 write(j,"OTHER-USER-DOCUMENT");{Ledger r(path);expect(!r.load()&&text(j)=="OTHER-USER-DOCUMENT"&&text(path)==a);}expect(DeleteFileW(j.c_str()));
 // Valid newer or unrelated file is never overwritten by a stale transaction.
 auto foreign=encode(Rows{{20261221,{200,300}}});write(path,foreign);write(j,journal::pack(a,true,b));{Ledger r(path);expect(!r.load()&&text(path)==foreign);}expect(DeleteFileW(j.c_str()));
 // Missing primary creation via the same folder-share restriction.
 expect(DeleteFileW(path.c_str())&&DeleteFileW(bak.c_str()));{Ledger r(path);expect(r.load());r.add(d,{123,456});expect(r.flush(true)&&!r.dirty);Rows rr;expect(decode(text(path),rr)&&rr[d].up==123&&rr[d].down==456);}
 write(path,a);{Ledger r(path);expect(r.load());r.add(d,{700000,300000});storageio::Handle reader(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,0,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,0));expect(reader);expect(!r.flush(false)&&r.dirty==1000000);}
 printf("PASS %d assertions: pinned-parent threshold, real file writes, final tail, exact-once redo, foreign files, sharing rejection; no driver invoked.\n",checks);return 0;
}
