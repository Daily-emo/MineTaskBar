// Recovery only: it cannot start a service, access a device or write a driver.
// Caller holds the existing single-owner lease and the exact verified SYS open.
// A borrowed (file-only) image is deliberately not deleted at session end.
static constexpr wchar_t BorrowedDisplay[]=L"TaskbarMonitor HAWK verified pre-existing image";
static bool sameServicePath(const wchar_t* a,const wchar_t* b) noexcept {
 if(!a||!b)return false;
 if(!std::wcsncmp(a,L"\\??\\",4)||!std::wcsncmp(a,L"\\\\?\\",4))a+=4;
 return CompareStringOrdinal(a,-1,b,-1,TRUE)==CSTR_EQUAL;
}
bool recoverRegistration(bool &wasOurs,bool requireLegacyIdentity=false) noexcept {
 wasOurs=false;
 struct Service {SC_HANDLE h;~Service(){if(h)CloseServiceHandle(h);}void close(){if(h){CloseServiceHandle(h);h=nullptr;}}};
 Service manager{OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT)};
 if(!manager.h)return false;
 Service s{OpenServiceW(manager.h,ServiceName,SERVICE_QUERY_CONFIG|SERVICE_QUERY_STATUS|SERVICE_ENUMERATE_DEPENDENTS|SERVICE_STOP|DELETE)};
 if(!s.h){
    auto e=GetLastError();if(e==ERROR_SERVICE_DOES_NOT_EXIST)return true;
    if(e!=ERROR_SERVICE_MARKED_FOR_DELETE)return false;
    const auto end=GetTickCount64()+2000;
    do{Sleep(25);Service probe{OpenServiceW(manager.h,ServiceName,SERVICE_QUERY_STATUS)};
       if(probe.h){SetLastError(ERROR_BUSY);return false;}e=GetLastError();
       if(e==ERROR_SERVICE_DOES_NOT_EXIST)return true;if(e!=ERROR_SERVICE_MARKED_FOR_DELETE)return false;
    }while(GetTickCount64()<end);SetLastError(ERROR_TIMEOUT);return false;
 }
 alignas(QUERY_SERVICE_CONFIGW) BYTE buf[8192]{};DWORD n=0;
 auto*c=reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buf);
 if(!QueryServiceConfigW(s.h,c,sizeof buf,&n)||c->dwServiceType!=SERVICE_KERNEL_DRIVER||
    c->dwStartType!=SERVICE_DEMAND_START||!sameServicePath(c->lpBinaryPathName,stage_.image)||
    !c->lpDisplayName||(!*c->lpDisplayName)||
    (c->lpDependencies&&*c->lpDependencies)||(c->lpLoadOrderGroup&&*c->lpLoadOrderGroup)){
    SetLastError(ERROR_INVALID_DATA);return false;}
 const bool ownDisplay=!std::wcscmp(c->lpDisplayName,ServiceDisplay);
 const bool borrowed=!std::wcscmp(c->lpDisplayName,BorrowedDisplay);
 const bool legacy=!ownDisplay&&!borrowed&&verifiedLegacyClose(c->lpDisplayName);
 if((requireLegacyIdentity&&!legacy)||(!ownDisplay&&!borrowed&&!legacy)){SetLastError(ERROR_INVALID_DATA);return false;}
 auto alone=[&](){DWORD size=0,count=0;return EnumDependentServicesW(s.h,SERVICE_ACTIVE,nullptr,0,&size,&count)&&!count;};
 auto status=[&](SERVICE_STATUS& v){return QueryServiceStatus(s.h,&v)&&v.dwServiceType==SERVICE_KERNEL_DRIVER;};
 SERVICE_STATUS v{};
 if(!alone()||!status(v))return false;
 if(v.dwCurrentState==SERVICE_RUNNING){
    if(!(v.dwControlsAccepted&SERVICE_ACCEPT_STOP)){SetLastError(ERROR_SERVICE_CANNOT_ACCEPT_CTRL);return false;}
    if(!ControlService(s.h,SERVICE_CONTROL_STOP,&v)&&GetLastError()!=ERROR_SERVICE_NOT_ACTIVE)return false;
 }else if(v.dwCurrentState!=SERVICE_STOPPED&&v.dwCurrentState!=SERVICE_STOP_PENDING){SetLastError(ERROR_BUSY);return false;}
 const auto stopEnd=GetTickCount64()+6000;
 for(;;){if(!status(v))return false;if(v.dwCurrentState==SERVICE_STOPPED)break;
    if((v.dwCurrentState!=SERVICE_STOP_PENDING&&v.dwCurrentState!=SERVICE_RUNNING)||GetTickCount64()>=stopEnd){SetLastError(ERROR_TIMEOUT);return false;}Sleep(25);}
 if(!alone()||(!DeleteService(s.h)&&GetLastError()!=ERROR_SERVICE_MARKED_FOR_DELETE))return false;
 s.close();const auto deleteEnd=GetTickCount64()+2000;
 for(;;){Service probe{OpenServiceW(manager.h,ServiceName,SERVICE_QUERY_STATUS)};
    if(!probe.h){const auto e=GetLastError();if(e==ERROR_SERVICE_DOES_NOT_EXIST){wasOurs=ownDisplay||legacy;return true;}
       if(e!=ERROR_SERVICE_MARKED_FOR_DELETE)return false;}
    if(GetTickCount64()>=deleteEnd){SetLastError(ERROR_TIMEOUT);return false;}Sleep(25);}
}