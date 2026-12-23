#pragma once
#include <windows.h>
#include <atomic>
#include <string>
#include <string_view>

namespace tb::storageio {
enum class Read { Ok, Missing, Unavailable, Invalid };
struct Handle {
    HANDLE value = INVALID_HANDLE_VALUE;
    explicit Handle(HANDLE h=INVALID_HANDLE_VALUE) : value(h) {}
    Handle(const Handle&)=delete;
    Handle& operator=(const Handle&)=delete;
    ~Handle(){if(value!=INVALID_HANDLE_VALUE) CloseHandle(value);}
    explicit operator bool() const { return value!=INVALID_HANDLE_VALUE; }
};
inline Read read(const std::wstring& path, std::string& out) {
    Handle h(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
                         nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    if(!h){ auto e=GetLastError(); return e==ERROR_FILE_NOT_FOUND?Read::Missing:Read::Unavailable; }
    LARGE_INTEGER n{}; if(!GetFileSizeEx(h.value,&n)) return Read::Unavailable;
    if(n.QuadPart<=0 || n.QuadPart>8*1024*1024) return Read::Invalid;
    std::string tmp(static_cast<size_t>(n.QuadPart),'\0'); DWORD received{};
    if(!ReadFile(h.value,tmp.data(),static_cast<DWORD>(tmp.size()),&received,nullptr)
        || received!=tmp.size()) return Read::Unavailable;
    out.swap(tmp); return Read::Ok;
}
inline std::wstring tempName(const std::wstring& path) {
    static std::atomic<unsigned> serial{};
    return path+L".tmp."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())+L"."+std::to_wstring(++serial);
}
inline bool atomicWrite(const std::wstring& path,std::string_view bytes) {
    if(bytes.size()>MAXDWORD) return false;
    auto temp=tempName(path);
    bool ok=false;
    {
        Handle h(CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr));
        if(!h) return false;
        DWORD count{};
        ok=WriteFile(h.value,bytes.data(),static_cast<DWORD>(bytes.size()),&count,nullptr)
            && count==bytes.size() && FlushFileBuffers(h.value);
    }
    if(ok) ok=MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=0;
    if(!ok) DeleteFileW(temp.c_str());
    return ok;
}
// A short local transaction mutex; a crashed writer cannot leave a held lock.
inline HANDLE transaction(const std::wstring& path) {
    return CreateFileW((path+L".txn").c_str(),GENERIC_WRITE|DELETE,0,nullptr,OPEN_ALWAYS,
                       FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,nullptr);
}
}
