#pragma once
#include "../core/thermal_events.hpp"
#include <array>
#include <string>
#include <string_view>

namespace tb::thermal_history {
using Records=std::vector<Episode>;

// Only rows are persistent. Never restore the detector's active flags or
// candidate sample. Retain distinct same-second events within each session.
inline Records combine(const Records& session,const Records& saved){
    const auto count=std::min(session.size(),ThermalEvents::capacity);
    Records result(session.begin(),session.begin()+count);
    std::array<bool,ThermalEvents::capacity> matched{};
    for(const auto& old:saved){
        if(result.size()==ThermalEvents::capacity)break;
        std::size_t i=0;
        while(i<count&&(matched[i]||session[i]!=old))++i;
        if(i<count)matched[i]=true;
        else result.push_back(old);
    }
    return result;
}

namespace detail {
using Text=std::wstring_view;
inline constexpr Text section=L"TemperatureHistory";
inline constexpr std::uint64_t lastSecond=253402300799ULL; // 9999-12-31 UTC
inline Text trim(Text t){
    const auto first=t.find_first_not_of(L" \t");
    return first==Text::npos?Text{}:t.substr(first,t.find_last_not_of(L" \t")-first+1);
}
inline bool same(Text a,Text b){
    if(a.size()!=b.size())return false;
    auto fold=[](wchar_t c){return c>=L'A'&&c<=L'Z'?c+(L'a'-L'A'):c;};
    for(std::size_t i=0;i<a.size();++i)if(fold(a[i])!=fold(b[i]))return false;
    return true;
}
inline bool number(Text text,std::uint64_t maximum,std::uint64_t& value){
    if(text.empty()||text.size()>12||(text.size()>1&&text.front()==L'0'))return false;
    value=0;
    for(wchar_t c:text){
        if(c<L'0'||c>L'9')return false;
        value=value*10+unsigned(c-L'0');
    }
    return value<=maximum;
}
inline bool valid(const Episode& row){
    if(!row.started||row.started>lastSecond||!std::isfinite(row.peak)||row.peak<0||row.peak>125)return false;
    if(row.spread&&(!std::isfinite(*row.spread)||*row.spread<0||*row.spread>145||
                   std::round(*row.spread*1000)>std::round(row.peak*1000)+20000))return false;
    if(row.kind==EpisodeKind::HighTemperature)
        return std::round(row.peak*1000)>ThermalEvents::highLimit*1000;
    return row.kind==EpisodeKind::CoreSpread&&row.spread&&
           std::round(*row.spread*1000)>thermal_frame::spreadLimit*1000;
}
// Event1=Unix seconds,peak in milli-Celsius,max spread in milli-Celsius or -,High|Spread
inline bool parseRow(Text value,Episode& row){
    std::array<Text,3> numbers{};
    for(auto& part:numbers){
        auto comma=value.find(L',');
        if(comma==Text::npos)return false;
        part=trim(value.substr(0,comma));value.remove_prefix(comma+1);
    }
    value=trim(value);
    if(value==L"High")row.kind=EpisodeKind::HighTemperature;
    else if(value==L"Spread")row.kind=EpisodeKind::CoreSpread;
    else return false;
    std::uint64_t peak{},spread{};
    if(!number(numbers[0],lastSecond,row.started)||!number(numbers[1],125000,peak))return false;
    row.peak=double(peak)/1000;
    if(numbers[2]!=L"-"){
        if(!number(numbers[2],145000,spread))return false;
        row.spread=double(spread)/1000;
    }
    return valid(row);
}
inline std::wstring formatRow(const Episode& row){
    const auto milli=[](double n){return std::to_wstring(std::lround(n*1000));};
    return std::to_wstring(row.started)+L","+milli(row.peak)+L","+
           (row.spread?milli(*row.spread):L"-")+(row.kind==EpisodeKind::CoreSpread?L",Spread":L",High");
}

struct Line {std::size_t start{},from{},to{},comment{},end{};};
struct Parsed {
    Records rows;
    std::array<Line,ThermalEvents::capacity> lines{};
    std::size_t afterHeader=Text::npos;
};
inline bool inspect(Text text,Parsed& parsed){
    if(text.find(L'\0')!=Text::npos)return false;
    bool active=false;
    for(std::size_t pos=text.starts_with(L'\ufeff')?1:0;pos<text.size();){
        const auto start=pos;
        auto end=text.find_first_of(L"\r\n",start);
        if(end==Text::npos)end=text.size();
        pos=end;
        if(pos<text.size()&&text[pos]==L'\r')++pos;
        if(pos<text.size()&&text[pos]==L'\n')++pos;
        auto line=trim(text.substr(start,end-start));
        if(line.empty()||line.front()==L';'||line.front()==L'#')continue;
        if(line.front()==L'['){
            const auto close=line.find(L']');
            const auto name=trim(line.substr(1,close==Text::npos?Text::npos:close-1));
            const bool target=same(name,section);
            if(close==Text::npos){
                if(active||target)return false;
                continue;
            }
            active=target;
            if(target){
                auto tail=trim(line.substr(close+1));
                if(parsed.afterHeader!=Text::npos||(!tail.empty()&&tail.front()!=L';'&&tail.front()!=L'#'))return false;
                parsed.afterHeader=pos;
            }
            continue;
        }
        if(!active)continue;
        const auto eq=line.find(L'=');
        if(eq==Text::npos)return false;
        auto key=trim(line.substr(0,eq));
        if(key.empty())return false;
        if(!same(key.substr(0,5),L"Event"))continue;
        if(key.size()>5&&((key[5]>=L'A'&&key[5]<=L'Z')||(key[5]>=L'a'&&key[5]<=L'z')||key[5]==L'_'))
            continue; // e.g. EventColor is an unrelated setting, not a numbered row
        const auto i=parsed.rows.size();
        if(i>=parsed.lines.size()||key.size()!=6||key[5]!=wchar_t(L'1'+i))return false;
        auto rhs=line.substr(eq+1);
        const auto comment=rhs.find_first_of(L";#");
        const auto value=trim(rhs.substr(0,comment));
        Episode row{};
        if(!parseRow(value,row))return false;
        const auto from=std::size_t(value.data()-text.data());
        parsed.lines[i]={start,from,from+value.size(),comment==Text::npos?pos:
                         std::size_t(rhs.data()-text.data())+comment,pos};
        parsed.rows.push_back(row);
    }
    return true;
}
} // namespace detail

inline bool decode(std::wstring_view text,Records& out){
    detail::Parsed parsed;
    if(!detail::inspect(text,parsed))return false;
    out.swap(parsed.rows);return true;
}
inline bool encode(std::wstring_view text,const Records& rows,std::wstring& out){
    using namespace detail;
    Parsed parsed;
    if(rows.size()>ThermalEvents::capacity||!std::all_of(rows.begin(),rows.end(),valid)||!inspect(text,parsed))return false;
    if(parsed.rows==rows){out=std::wstring(text);return true;}
    const Text eol=text.find(L"\r\n")!=Text::npos?L"\r\n":text.find(L'\n')!=Text::npos?L"\n":
                   text.find(L'\r')!=Text::npos?L"\r":L"\r\n";
    std::wstring next;
    auto ensureLine=[&]{
        if(!next.empty()&&next.back()!=L'\n'&&next.back()!=L'\r'&&next!=L"\ufeff")next+=eol;
    };
    std::size_t cursor=parsed.afterHeader;
    if(cursor==Text::npos){
        next=text;cursor=text.size();ensureLine();next+=L"[TemperatureHistory]";next+=eol;
    }else next.assign(text.substr(0,cursor));
    for(std::size_t i=0;i<parsed.rows.size();++i){
        auto line=parsed.lines[i];
        next+=text.substr(cursor,line.start-cursor);
        if(i<rows.size()){
            next+=text.substr(line.start,line.from-line.start);
            next+=formatRow(rows[i]);
            next+=text.substr(line.to,line.end-line.to);
        }else if(line.comment<line.end)next+=text.substr(line.comment,line.end-line.comment);
        cursor=line.end;
    }
    for(std::size_t i=parsed.rows.size();i<rows.size();++i){
        ensureLine();next+=L"Event"+std::to_wstring(i+1)+L"="+formatRow(rows[i]);next+=eol;
    }
    next+=text.substr(cursor);
    out.swap(next);return true;
}
}
