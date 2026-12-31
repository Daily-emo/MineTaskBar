// Included in the worker's private namespace. One path, no fallback, no on-disk receipt.
struct PortableStage {
    wchar_t image[32768]{};
    std::unique_ptr<Handle[]> parents;
    Handle identity,reader;

    static bool erase(HANDLE file) noexcept {
        FILE_DISPOSITION_INFO disposition{TRUE};
        return SetFileInformationByHandle(file,FileDispositionInfo,&disposition,sizeof disposition)!=FALSE;
    }
    static void close(Handle& file) noexcept {
        if(file.good())CloseHandle(file.h);
        file.h=nullptr;
    }
    void retain() noexcept {close(identity);}
    bool finish() noexcept {
        // Reopen the file object that we created, never delete a replacement by name.
        close(reader);
        if(!identity.good())return true;
        Handle remove(ReOpenFile(identity.h,DELETE|FILE_READ_ATTRIBUTES,FILE_SHARE_READ,
                                 FILE_FLAG_OPEN_REPARSE_POINT));
        BY_HANDLE_FILE_INFORMATION info{};
        const bool ok=remove.good()&&GetFileInformationByHandle(remove.h,&info)&&
            info.nNumberOfLinks==1&&!(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))&&
            erase(remove.h);
        close(identity);
        return ok;
    }
    ~PortableStage(){if(!finish())OutputDebugStringW(L"TaskbarMonitor: HAWK.sys cleanup incomplete");}

    bool pinParents() noexcept {
        const wchar_t root[]={image[0],L':',L'\\',0};
        const auto type=GetDriveTypeW(root);
        if(type!=DRIVE_FIXED&&type!=DRIVE_REMOVABLE)return false;
        // Hold the actual directories while SCM uses the path. No volume ACL scan.
        const auto count=std::count(image+3,image+std::wcslen(image),L'\\');
        if(!count)return true;
        parents.reset(new(std::nothrow) Handle[count]);
        if(!parents)return false;
        std::size_t i=0;
        for(auto* slash=std::wcschr(image+3,L'\\');slash;slash=std::wcschr(slash+1,L'\\')){
            *slash=0;
            auto& dir=parents[i++];
            dir.h=CreateFileW(image,FILE_LIST_DIRECTORY,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
            *slash=L'\\';
            BY_HANDLE_FILE_INFORMATION info{};
            if(!dir.good()||!GetFileInformationByHandle(dir.h,&info)||
               !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)||(info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT))return false;
        }
        return true;
    }
    // Open read-only, pin identically to fresh staging, validate before any SCM change.
    enum class Existing { refused, retirementOnly, trusted };
    Existing pinExisting() noexcept {
        reader.h=CreateFileW(image,GENERIC_READ|READ_CONTROL,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
                             FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        BY_HANDLE_FILE_INFORMATION info{};
        if(!reader.good()||!GetFileInformationByHandle(reader.h,&info)||
           info.nNumberOfLinks!=1||!(info.nFileIndexHigh|info.nFileIndexLow)||
           info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT)||
           !verifiedBytes(reader.h))return Existing::refused;
        return protectedDriverHandle(reader.h)?Existing::trusted:Existing::retirementOnly;
    }
    bool ownExisting() noexcept {
        // Hold a stable identity before closing the pin, so cleanup never deletes by path/name.
        identity.h=ReOpenFile(reader.h,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,FILE_FLAG_OPEN_REPARSE_POINT);
        return identity.good();
    }
    // Called only AFTER the positively identified service is stopped AND is absent from SCM.
    bool releaseForReplacement() noexcept {
        if(!ownExisting())return false;
        close(reader);
        const auto end=GetTickCount64()+1800;
        for(;;){
            Handle del(ReOpenFile(identity.h,DELETE|FILE_READ_ATTRIBUTES,FILE_SHARE_READ,FILE_FLAG_OPEN_REPARSE_POINT));
            BY_HANDLE_FILE_INFORMATION info{};
            if(del.good()&&GetFileInformationByHandle(del.h,&info)&&info.nNumberOfLinks==1&&
               !(info.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))&&erase(del.h)){
                close(del);close(identity);break;
            }
            const auto err=GetLastError();close(del);
            if((err!=ERROR_SHARING_VIOLATION&&err!=ERROR_LOCK_VIOLATION)||GetTickCount64()>=end){retain();SetLastError(err);return false;}
            Sleep(25);
        }
        for(;;){
            auto attr=GetFileAttributesW(image);
            if(attr==INVALID_FILE_ATTRIBUTES){auto err=GetLastError();if(err==ERROR_FILE_NOT_FOUND)return true;
                if(err!=ERROR_ACCESS_DENIED&&err!=ERROR_SHARING_VIOLATION)return false;}
            if(GetTickCount64()>=end){SetLastError(ERROR_BUSY);return false;}Sleep(25);
        }
    }
    int Create() noexcept {
        const auto n=GetModuleFileNameW(nullptr,image,DWORD(std::size(image)));
        if(!taskbar::driver_path::BesideExe(image,n)||!pinParents())return local_directory_failed;
        return CreateImage();
    }
    // Reuse the same already-pinned directory chain; create-new is the only write mode.
    int CreateImage() noexcept {
        const auto resource=FindResourceW(nullptr,MAKEINTRESOURCEW(207),MAKEINTRESOURCEW(10));
        if(!resource)return integrity_or_provisioning_failure;
        const DWORD size=SizeofResource(nullptr,resource);
        const auto loaded=LoadResource(nullptr,resource);
        std::unique_ptr<unsigned char[]> unpacked;
        const void* bytes=verifiedDriverResource<DriverBytes>(loaded?LockResource(loaded):nullptr,
                                                            size,unpacked,sha256Bytes);
        if(!bytes)return integrity_or_provisioning_failure;
        // Restrict only our new file. The user's EXE folder and drive ACLs are untouched.
        SecuritySnapshot security;
        if(!ConvertStringSecurityDescriptorToSecurityDescriptorW(
             L"O:BAG:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)",SDDL_REVISION_1,&security.sd,nullptr))return permission_denied;
        SECURITY_ATTRIBUTES sa{sizeof(sa),security.sd,FALSE};
        Handle writer(CreateFileW(image,GENERIC_WRITE|DELETE|FILE_READ_ATTRIBUTES,FILE_SHARE_READ,&sa,
                                 CREATE_NEW,FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr));
        if(!writer.good()){
            const auto e=GetLastError();
            return e==ERROR_FILE_EXISTS||e==ERROR_ALREADY_EXISTS?local_file_exists:local_directory_failed;
        }
        DWORD written=0;
        BY_HANDLE_FILE_INFORMATION created{};
        if(GetFileInformationByHandle(writer.h,&created)&&created.nNumberOfLinks==1&&
           WriteFile(writer.h,bytes,DriverBytes,&written,nullptr)&&written==DriverBytes&&FlushFileBuffers(writer.h)){
            identity.h=ReOpenFile(writer.h,FILE_READ_ATTRIBUTES,
                FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,FILE_FLAG_OPEN_REPARSE_POINT);
        }
        if(!identity.good())return erase(writer.h)?local_directory_failed:incomplete_cleanup;
        close(writer);
        reader.h=CreateFileW(image,GENERIC_READ|READ_CONTROL,FILE_SHARE_READ,nullptr,
                             OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        BY_HANDLE_FILE_INFORMATION pinned{};
        if(!reader.good()||!GetFileInformationByHandle(reader.h,&pinned)||pinned.nNumberOfLinks!=1||
           pinned.dwVolumeSerialNumber!=created.dwVolumeSerialNumber||
           pinned.nFileIndexHigh!=created.nFileIndexHigh||pinned.nFileIndexLow!=created.nFileIndexLow||
           !(created.nFileIndexHigh|created.nFileIndexLow)||
           !protectedDriverHandle(reader.h)||!verifiedBytes(reader.h))return integrity_or_provisioning_failure;
        return success;
    }
};
