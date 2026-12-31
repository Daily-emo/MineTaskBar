// RamCleaner embedded engine. Original algorithm: Henry++, Mem Reduct v3.5.2;
// see NOTICE.md and LICENSE.GPL-3.0.txt. No changes to the process token.
#include "engine.h"
#include "platform.h"
#include "memory_cleaner.inc"

_Static_assert(REDUCT_MASK_DEFAULT == 0xE7, "default cleaner mask was changed");
_Static_assert(sizeof(long long)==8 && sizeof(int)==4, "C ABI layout");
_Static_assert(sizeof(SYSTEM_FILECACHE_INFORMATION)==64 && sizeof(MEMORY_COMBINE_INFORMATION_EX)==24 &&
               sizeof(MOUNTMGR_MOUNT_POINT)==24, "x64 native ABI");

/* Keep the process/UI identity completely untouched. Enable only the two original
   privileges on a private impersonation token before installing it on the caller.
   Reject a preexisting thread identity instead of overwriting or borrowing it. */
static HANDLE begin_scope(void) {
    HANDLE token=NULL, isolated=NULL, existing=NULL;
    TOKEN_ELEVATION elevation={0};
    DWORD size=0;
    TOKEN_PRIVILEGES one={0};
    if(OpenThreadToken(GetCurrentThread(),TOKEN_QUERY,TRUE,&existing)) {
        CloseHandle(existing); return NULL;
    }
    if(GetLastError()!=ERROR_NO_TOKEN) return NULL;
    if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY|TOKEN_DUPLICATE,&token)) return NULL;
    BOOL ok=GetTokenInformation(token,TokenElevation,&elevation,sizeof(elevation),&size)
        && elevation.TokenIsElevated && DuplicateTokenEx(token,TOKEN_QUERY|TOKEN_ADJUST_PRIVILEGES|TOKEN_IMPERSONATE,
             NULL,SecurityImpersonation,TokenImpersonation,&isolated);
    CloseHandle(token);
    if(!ok) return NULL;
    one.PrivilegeCount=1;
    one.Privileges[0].Attributes=SE_PRIVILEGE_ENABLED;
    const WCHAR* const names[]={SE_PROF_SINGLE_PROCESS_NAME, SE_INCREASE_QUOTA_NAME};
    for(unsigned i=0;i<2;++i) {
        if(!LookupPrivilegeValueW(NULL,names[i],&one.Privileges[0].Luid)) {ok=FALSE;break;}
        SetLastError(ERROR_SUCCESS);
        if(!AdjustTokenPrivileges(isolated,FALSE,&one,0,NULL,NULL) || GetLastError()!=ERROR_SUCCESS) {ok=FALSE;break;}
    }
    if(ok && SetThreadToken(NULL,isolated)) return isolated;
    CloseHandle(isolated); return NULL;
}

int tb_cleaner_run(long long* availableDelta,int* sampleValid) {
    if(availableDelta) *availableDelta=0;
    if(sampleValid) *sampleValid=0;
    if(!availableDelta || !sampleValid) return 5;
    HANDLE isolated=begin_scope();
    if(!isolated) return 1;
    MEMORY_CLEANER_RESULT result;
    memory_cleaner_run(REDUCT_MASK_DEFAULT,NULL,NULL,&result);
    BOOL restored=RevertToSelf();
    if(!restored) {
        // Worst-case cleanup: disable privileges on the disposable token and
        // detach it explicitly. The dedicated worker must not be reused.
        AdjustTokenPrivileges(isolated,TRUE,NULL,0,NULL,NULL);
        restored=SetThreadToken(NULL,NULL);
    }
    CloseHandle(isolated);
    if(!restored) return 1;
    *availableDelta=result.available_change_bytes;
    *sampleValid=result.available_change_valid!=0;
    return result.failed_mask ? 4 : *sampleValid ? 0 : 5;
}
