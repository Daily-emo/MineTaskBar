#pragma once
#include <string>
#include <string_view>
namespace tb::cleanup_shape {
inline bool eq(std::wstring_view a,std::wstring_view b){
 if(a.size()!=b.size())return false;
 for(std::size_t i=0;i<a.size();++i){auto x=a[i],y=b[i];if(x>=L'A'&&x<=L'Z')x+=32;if(y>=L'A'&&y<=L'Z')y+=32;if(x!=y)return false;}return true;}
inline std::wstring_view leaf(std::wstring_view p){auto i=p.rfind(L'\\');return i==p.npos?p:p.substr(i+1);}
inline std::wstring_view dir(std::wstring_view p){auto i=p.rfind(L'\\');return i==p.npos?std::wstring_view{}:p.substr(0,i);}
inline bool portablePath(std::wstring_view p){
 if(p.size()<4||!((p[0]>=L'A'&&p[0]<=L'Z')||(p[0]>=L'a'&&p[0]<=L'z'))||p[1]!=L':'||p[2]!=L'\\')return false;
 if(p.find_first_of(L"\"/|*?<>%",3)!=p.npos||p.find(L':',3)!=p.npos||p.find(L"\\\\")!=p.npos)return false;
 for(std::size_t i=3;i<p.size();){auto j=p.find(L'\\',i);auto part=p.substr(i,j==p.npos?j:j-i);if(part.empty()||part.back()==L'.'||part.back()==L' ')return false;if(j==p.npos)break;i=j+1;}return !leaf(p).empty();}
inline bool alias(std::wstring_view f){
 if(eq(f,L"TaskbarMonitor.exe"))return true;
 if(f.size()<20||!eq(f.substr(0,14),L"TaskbarMonitor")||!eq(f.substr(f.size()-4),L".exe"))return false;
 f=f.substr(14,f.size()-18);if(!f.empty()&&f.front()==L' ')f.remove_prefix(1);if(f.size()<3||f.size()>11||f.front()!=L'('||f.back()!=L')')return false;
 for(auto c:f.substr(1,f.size()-2))if(c<L'0'||c>L'9')return false;return true;}
inline bool ownPath(std::wstring_view old,std::wstring_view current){
 if(!portablePath(old)||!portablePath(current))return false;
 return eq(old,current)||(eq(dir(old),dir(current))&&alias(leaf(old))&&alias(leaf(current)));}

enum class RunKind{missing,owned,foreign,unreadable};
enum class StartupCase{off,legacyNormal,scheduled,cleanupOnly,keepOrClose,unknown,error};
inline RunKind runShape(std::wstring_view raw,std::wstring_view image,std::wstring& path) {
 path.clear();if(raw.size()<4||raw.front()!=L'"')return RunKind::foreign;
 auto quote=raw.find(L'"',1);if(quote==raw.npos)return RunKind::foreign;auto tail=raw.substr(quote+1);
 if(!tail.empty()&&tail!=L" --logon-normal"&&tail!=L" --logon-admin")return RunKind::foreign;
 auto p=raw.substr(1,quote-1);if(!ownPath(p,image))return RunKind::foreign;path=p;return RunKind::owned;
}
enum class TaskShape{missing,current,stale,foreign,unreadable};
inline StartupCase combined(RunKind run,TaskShape task,bool oldCopy){
 if(run==RunKind::unreadable||task==TaskShape::unreadable)return StartupCase::error;
 if(run==RunKind::foreign||task==TaskShape::foreign)return StartupCase::unknown;
 if(task==TaskShape::current)return run==RunKind::owned?StartupCase::keepOrClose:StartupCase::scheduled;
 if(task==TaskShape::stale)return StartupCase::cleanupOnly;
 if(run==RunKind::owned)return oldCopy?StartupCase::cleanupOnly:StartupCase::legacyNormal;
 return StartupCase::off;
}
}
