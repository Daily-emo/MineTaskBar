#pragma once
#include <cstdint>
#include <cwchar>
namespace tb::session_recovery {
// Immutable evidence from this program's CreateService call, never a filesystem flag.
struct Mark{std::uint32_t pid=0;std::uint64_t born=0;std::uint32_t volume=0;std::uint64_t index=0;};
inline constexpr wchar_t prefix[]=L"TaskbarMonitor HAWK temperature session [TM1:";
inline bool format(const Mark&m,wchar_t(&s)[112])noexcept{
 if(!m.pid||!m.born||!m.index)return false;
 return std::swprintf(s,112,L"%ls%08X:%016llX:%08X:%016llX]",prefix,(unsigned)m.pid,(unsigned long long)m.born,(unsigned)m.volume,(unsigned long long)m.index)>0;
}
inline bool parse(const wchar_t*s,Mark&m)noexcept{
 if(!s)return false;for(const wchar_t*p=prefix;*p;++p,++s)if(*s!=*p)return false;
 auto hex=[&](unsigned n,std::uint64_t&v){v=0;while(n--){unsigned c=*s++;if(c>='0'&&c<='9')c-='0';else if(c>='A'&&c<='F')c-='A'-10;else return false;v=(v<<4)|c;}return true;};
 std::uint64_t a=0,b=0,c=0,d=0;if(!hex(8,a)||*s++!=L':'||!hex(16,b)||*s++!=L':'||!hex(8,c)||*s++!=L':'||!hex(16,d)||*s++!=L']'||*s||!a||!b||!d)return false;
 m={static_cast<std::uint32_t>(a),b,static_cast<std::uint32_t>(c),d};return true;
}
}
