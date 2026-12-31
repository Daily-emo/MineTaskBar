#pragma once
// Legacy-compatible commit for history_traffic.dat only. This file never names
// or mutates drivers, session state, application files or settings.
#include "io.hpp"
#include <algorithm>
#include <charconv>
#include <cstring>
#include <optional>
#include <vector>

namespace tb::journal {
using storageio::Handle;
constexpr size_t cap=8*1024*1024;
enum class Outcome { Failed, Done, DurableRedo };
struct Frame{std::string oldBytes,newBytes; bool oldExisted{};};
inline uint64_t hash(std::string_view s){uint64_t n=14695981039346656037ull;for(unsigned char c:s)n=(n^c)*1099511628211ull;return n;}
inline void put(std::string& s,uint64_t v){for(int i=0;i<8;++i)s.push_back(char(v>>(8*i)));}
inline uint64_t get(std::string_view s,size_t p){uint64_t v=0;for(size_t i=0;i<8;++i)v|=uint64_t((unsigned char)s[p+i])<<(8*i);return v;}
inline std::string pack(std::string_view old,bool exists,std::string_view next){
 std::string raw="TB-RDO/1";put(raw,exists?1:0);put(raw,old.size());put(raw,next.size());
 raw+=old;raw+=next;put(raw,hash(raw));return raw;
}
inline bool unpack(std::string_view raw,Frame& f){
 if(raw.size()<40||raw.substr(0,8)!="TB-RDO/1")return false;
 uint64_t exists=get(raw,8),a=get(raw,16),b=get(raw,24);
 if(exists>1||a>cap||!b||b>cap||(!exists&&a)||raw.size()!=40+a+b||get(raw,32+a+b)!=hash(raw.substr(0,32+a+b)))return false;
 f.oldExisted=exists!=0;f.oldBytes=std::string(raw.substr(32,a));f.newBytes=std::string(raw.substr(32+a,b));return true;
}
inline bool readHandle(HANDLE h,std::string& out,size_t limit){
 LARGE_INTEGER n{},zero{};if(!GetFileSizeEx(h,&n)||n.QuadPart<0||uint64_t(n.QuadPart)>limit||!SetFilePointerEx(h,zero,nullptr,FILE_BEGIN))return false;
 std::string bytes(size_t(n.QuadPart),'\0');DWORD got{};if(n.QuadPart&&(!ReadFile(h,bytes.data(),DWORD(bytes.size()),&got,nullptr)||got!=bytes.size()))return false;
 out.swap(bytes);return true;
}
inline bool writeHandle(HANDLE h,std::string_view s){
 LARGE_INTEGER zero{};DWORD wrote{};return SetFilePointerEx(h,zero,nullptr,FILE_BEGIN)&&WriteFile(h,s.data(),DWORD(s.size()),&wrote,nullptr)&&wrote==s.size()&&SetEndOfFile(h)&&FlushFileBuffers(h);
}
// A caught partial WriteFile has a new prefix followed by the old suffix;
// sector-torn/miscellaneous corruptions leave both snapshots intact for recovery.
inline bool fromInterrupted(std::string_view now,std::string_view old,std::string_view next){
 if(now==old||now==next)return true;
 if(now.size()<old.size()||now.size()>std::max(old.size(),next.size()))return false;
 size_t prefix=0;while(prefix<now.size()&&prefix<next.size()&&now[prefix]==next[prefix])++prefix;
 return prefix==now.size()||(now.size()==old.size()&&now.substr(prefix)==old.substr(prefix));
}
inline HANDLE openData(const std::wstring& path,bool create){
 return CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,create?OPEN_ALWAYS:OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
}
inline bool exactWrite(HANDLE file,const std::string& data){
 if(!writeHandle(file,data))return false;std::string v;return readHandle(file,v,cap)&&v==data;
}
enum class FileState{Absent,Valid,Invalid,Blocked};
inline FileState fetch(const std::wstring& path,Frame& f){
 Handle file(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
 if(!file)return GetLastError()==ERROR_FILE_NOT_FOUND?FileState::Absent:FileState::Blocked;
 std::string b;if(!readHandle(file.value,b,2*cap+40))return FileState::Blocked;
 if(unpack(b,f))return FileState::Valid;
 const std::string_view magic="TB-RDO/1";
 if(!b.empty() && std::string_view(b).substr(0,std::min(b.size(),magic.size()))!=magic.substr(0,std::min(b.size(),magic.size())))return FileState::Blocked;
 return FileState::Invalid;
}
// Caller holds the ordinary Ledger .txn exclusivity. Never accept an
// unsupported/newer/externally changed main as our own interrupted write.
template<class Valid> bool recover(const std::wstring& path,Valid valid){
 const auto redo=path+L".redo";Frame f;
 const auto fs=fetch(redo,f);if(fs==FileState::Absent)return true;if(fs==FileState::Blocked)return false;
 if(fs==FileState::Invalid){
  // Mutation starts only after the journal is fully flushed. A short journal
  // plus an intact primary is an interrupted prepare, not a replacement.
  std::string main;auto st=storageio::read(path,main);
  if(st==storageio::Read::Ok&&valid(main))return DeleteFileW(redo.c_str())!=FALSE;
  if(st==storageio::Read::Missing)return DeleteFileW(redo.c_str())!=FALSE;
  return false;
 }
 if(!valid(f.newBytes))return false;
 {
  Handle data(openData(path,!f.oldExisted));if(!data)return false;
  std::string now;if(!readHandle(data.value,now,cap))return false;
  if(now!=f.newBytes){
   if(!fromInterrupted(now,f.oldBytes,f.newBytes))return false;
   if(!exactWrite(data.value,f.newBytes))return false;
  }
 }
 return DeleteFileW(redo.c_str())!=FALSE;
}
// First try the usual native atomic rename. Only an actual rename sharing
// violation selects the redo path; ACL failures and unsupported formats don't.
inline Outcome commit(const std::wstring& path,const std::string& original,bool exists,const std::string& next){
 if(next.size()>cap||original.size()>cap)return Outcome::Failed;
 const auto tmp=storageio::tempName(path);
 {
  Handle file(CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
  if(!file)return Outcome::Failed;
  if(!writeHandle(file.value,next)) {CloseHandle(file.value);file.value=INVALID_HANDLE_VALUE;DeleteFileW(tmp.c_str());return Outcome::Failed;}
 }
 if(MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return Outcome::Done;
 const DWORD err=GetLastError();DeleteFileW(tmp.c_str());
 if(err!=ERROR_SHARING_VIOLATION)return Outcome::Failed;
 // Do not create or truncate the main file until a valid, durable redo exists.
 Handle current(exists?openData(path,false):INVALID_HANDLE_VALUE);
 if(exists){std::string before;if(!current||!readHandle(current.value,before,cap)||before!=original)return Outcome::Failed;}
 else if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES||GetLastError()!=ERROR_FILE_NOT_FOUND)return Outcome::Failed;
 const auto redo=path+L".redo";
 {
  Handle h(CreateFileW(redo.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
  if(!h)return Outcome::Failed;
  const auto raw=pack(original,exists,next);std::string check;
  if(!writeHandle(h.value,raw)||!readHandle(h.value,check,2*cap+40)||check!=raw){
   CloseHandle(h.value);h.value=INVALID_HANDLE_VALUE;DeleteFileW(redo.c_str());return Outcome::Failed;
  }
 }
 // From here this generation is committed exactly once. Later replay overwrites
 // from an exact snapshot; it never re-adds the original network deltas.
 if(!exists){current.value=CreateFileW(path.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);}
 if(!current||!exactWrite(current.value,next))return Outcome::DurableRedo;
 CloseHandle(current.value);current.value=INVALID_HANDLE_VALUE;
 return DeleteFileW(redo.c_str())?Outcome::Done:Outcome::DurableRedo;
}
} // namespace tb::journal
