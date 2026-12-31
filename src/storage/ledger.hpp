#pragma once
#include "../core/model.hpp"
#include "io.hpp"
#include "history_commit.hpp"
#include <charconv>
#include <cstdio>
#include <map>
#include <utility>

namespace tb {
using Rows=std::map<unsigned,Bytes>;
inline bool sumOk(u64 a,u64 b){return b<=UINT64_MAX-a;}
inline bool dateOk(unsigned n){
    if(n<19700101||n>99991231)return false;
    const unsigned y=n/10000,m=n/100%100,d=n%100;
    constexpr unsigned days[]{0,31,28,31,30,31,30,31,31,30,31,30,31};
    return m>=1&&m<=12&&d>=1&&d<=days[m]+(m==2&&y%4==0&&(y%100!=0||y%400==0));
}
inline unsigned dateToday(){SYSTEMTIME d{};GetLocalTime(&d);return d.wYear*10000u+d.wMonth*100u+d.wDay;}
inline bool readFile(const std::wstring&p,std::string&out){return storageio::read(p,out)==storageio::Read::Ok;}
inline bool atomicFile(const std::wstring&p,const std::string&data){return storageio::atomicWrite(p,data);}
inline u64 checksum(std::string_view s){u64 n=14695981039346656037ull;for(auto c:s){n^=(unsigned char)c;n*=1099511628211ull;}return n;}
inline bool num(std::string_view s,u64&n,int base=10){if(s.empty())return false;auto [p,e]=std::from_chars(s.data(),s.data()+s.size(),n,base);return e==std::errc{}&&p==s.end();}
inline std::string encode(const Rows&r){
    std::string body;for(auto&[d,b]:r)body+=std::to_string(d)+" "+std::to_string(b.up)+" "+std::to_string(b.down)+"\n";
    char buf[90];snprintf(buf,sizeof(buf),"TaskBar/1 %zu %016llx\n",r.size(),(unsigned long long)checksum(body));return buf+body;
}
inline bool decode(std::string_view s,Rows&result){
    auto end=s.find('\n');if(end==s.npos||!s.starts_with("TaskBar/1 "))return false;
    auto hdr=s.substr(10,end-10);auto sep=hdr.find(' ');u64 count=0,cs=0;
    if(sep==hdr.npos||!num(hdr.substr(0,sep),count)||!num(hdr.substr(sep+1),cs,16)||count>100000)return false;
    s.remove_prefix(end+1);if(checksum(s)!=cs)return false;Rows r;
    while(!s.empty()){
        auto pos=s.find('\n');if(pos==s.npos)return false;auto line=s.substr(0,pos);s.remove_prefix(pos+1);
        auto a=line.find(' ');if(a==line.npos)return false;auto b=line.find(' ',a+1);
        u64 day,up,dn;if(b==line.npos||!num(line.substr(0,a),day)||day>99991231||!dateOk(static_cast<unsigned>(day))||
            !num(line.substr(a+1,b-a-1),up)||!num(line.substr(b+1),dn)||!sumOk(up,dn)||
            !r.emplace(static_cast<unsigned>(day),Bytes{up,dn}).second)return false;
    }
    if(r.size()!=count)return false;result.swap(r);return true;
}
namespace ledger_detail {
enum class State { Missing, Valid, Invalid, Unavailable, Newer };
struct Generation { State state=State::Missing; std::string bytes; Rows rows; };
inline Generation generation(const std::wstring& path) {
    Generation g; auto r=storageio::read(path,g.bytes);
    if(r==storageio::Read::Unavailable)g.state=State::Unavailable;
    else if(r==storageio::Read::Invalid)g.state=State::Invalid;
    else if(r==storageio::Read::Ok){
        if(g.bytes.starts_with("TaskBar/")&&!g.bytes.starts_with("TaskBar/1 "))g.state=State::Newer;
        else g.state=decode(g.bytes,g.rows)?State::Valid:State::Invalid;
    }
    return g;
}
inline bool append(Rows& rows,unsigned date, Bytes b){
    if(!dateOk(date)||!sumOk(b.up,b.down))return false;
    auto it=rows.find(date);
    if(it==rows.end()){rows.emplace(date,b);return true;}
    auto& old=it->second;
    if(!sumOk(old.up,old.down)||!sumOk(old.up+old.down,b.up+b.down))return false;
    old.up+=b.up;old.down+=b.down;return true;
}
}
struct Ledger{
    std::wstring path; Rows rows; u64 dirty{}; bool writable=true;
    explicit Ledger(std::wstring p):path(std::move(p)){}
    bool recoveryNeeded() const {
        const DWORD a=GetFileAttributesW((path+L".redo").c_str());
        return a!=INVALID_FILE_ATTRIBUTES||GetLastError()!=ERROR_FILE_NOT_FOUND;
    }
    static bool knownRows(const std::string& raw){Rows check;return decode(raw,check);}
    bool load(){
        using namespace ledger_detail;
        if(dirty)return false; // Never discard bytes which have not reached disk.
        storageio::Handle startupGuard;
        if(recoveryNeeded()){
            startupGuard.value=storageio::transaction(path);
            if(!startupGuard||!journal::recover(path,knownRows))return writable=false;
        }
        auto current=generation(path);
        if(current.state==State::Valid){rows.swap(current.rows);hadDisk=hadPrimary=true;return writable=true;}
        if(current.state==State::Unavailable||current.state==State::Newer)return writable=false;
        // Earlier releases maintained a .bak. Consult it only if no readable
        // valid current generation exists; never write, rotate or delete it.
        auto backup=generation(path+L".bak");
        if(backup.state==State::Valid){
            rows.swap(backup.rows);hadDisk=true;
            return writable=true;
        }
        if(current.state==State::Missing&&backup.state==State::Missing&&!hadDisk){rows.clear();return writable=true;}
        return writable=false;
    }
    void add(unsigned day,Bytes b){
        if(!b.up&&!b.down)return;
        if(!ledger_detail::append(rows,day,b))return;
        // pending is a per-day subset of rows: an accepted row increment always fits here.
        ledger_detail::append(pending,day,b);
        u64 n=b.up+b.down;dirty=sumOk(dirty,n)?dirty+n:UINT64_MAX;
    }
    bool flush(bool final){
        using namespace ledger_detail;
        const bool repair=recoveryNeeded();
        if(!repair&&(!dirty||(!final&&dirty<1000000)))return true;
        storageio::Handle guard(storageio::transaction(path));
        if(!guard)return writable=false;
        if(repair&&!journal::recover(path,knownRows))return writable=false;
        if(!dirty||(!final&&dirty<1000000))return writable=true;
        auto current=generation(path);
        if(current.state==State::Unavailable||current.state==State::Newer)return writable=false;
        Rows merged;
        if(current.state==State::Valid)merged=std::move(current.rows);
        else{
            // A previously validated, newer primary vanished or became unreadable
            // during this session. Do not overwrite it with a stale legacy snapshot.
            if(hadPrimary)return writable=false;
            auto backup=generation(path+L".bak");
            if(backup.state==State::Valid)merged=std::move(backup.rows);
            else if(!(current.state==State::Missing&&backup.state==State::Missing&&!hadDisk))return writable=false;
        }
        // Merge only this process's uncommitted bytes, under the transaction lock.
        for(auto [day,b]:pending)if(!append(merged,day,b))return writable=false;
        if(merged.size()>100000)return writable=false;
        const auto status=journal::commit(path,current.bytes,current.state!=State::Missing,encode(merged));
        if(status==journal::Outcome::Failed)return writable=false;
        rows.swap(merged);pending.clear();dirty=0;hadDisk=hadPrimary=true;return writable=status==journal::Outcome::Done;
    }
private:
    Rows pending;
    bool hadDisk=false,hadPrimary=false;
};
}
