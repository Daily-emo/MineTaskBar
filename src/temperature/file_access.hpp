#pragma once
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
namespace tb::hawk_detail {
struct SecuritySnapshot{
   PSECURITY_DESCRIPTOR sd=nullptr;
   ~SecuritySnapshot(){if(sd)LocalFree(sd);}
};
inline bool trustedWriter(PSID sid){
   if(!sid||!IsValidSid(sid))return false;
   if(IsWellKnownSid(sid,WinLocalSystemSid)||IsWellKnownSid(sid,WinBuiltinAdministratorsSid))return true;
   PSID ti=nullptr;
   if(!ConvertStringSidToSidW(L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464",&ti))return false;
   const bool yes=EqualSid(sid,ti)!=FALSE;
   LocalFree(ti);
   return yes;
}
inline bool trustedFilesystemDescriptor(PSID owner,PACL acl,bool ancestor=false){
   if(!acl||!IsValidAcl(acl)||!trustedWriter(owner))return false;
   constexpr DWORD mutations=GENERIC_ALL|GENERIC_WRITE|FILE_WRITE_DATA|FILE_APPEND_DATA|FILE_WRITE_EA|
       FILE_WRITE_ATTRIBUTES|FILE_DELETE_CHILD|DELETE|WRITE_DAC|WRITE_OWNER;
   for(DWORD i=0;i<acl->AceCount;i++){
     void *a=nullptr;
     if(!GetAce(acl,i,&a)||!a)return false;
     auto *head=static_cast<ACE_HEADER*>(a);
     if(head->AceFlags&INHERIT_ONLY_ACE)continue;
     if(head->AceType==ACCESS_DENIED_ACE_TYPE)continue;
     if(head->AceType!=ACCESS_ALLOWED_ACE_TYPE)return false;
     auto *entry=static_cast<ACCESS_ALLOWED_ACE*>(a);
     // Creating a sibling alone cannot replace an existing protected child.
     const DWORD risk=ancestor?(GENERIC_ALL|GENERIC_WRITE|FILE_DELETE_CHILD|DELETE|WRITE_DAC|WRITE_OWNER|FILE_WRITE_ATTRIBUTES):mutations;
     if((entry->Mask&risk)&&!trustedWriter(&entry->SidStart))return false;
   }
   return true;
}
inline bool protectedDriverHandle(HANDLE f,bool ancestor=false){
   SecuritySnapshot snap;PSID owner=nullptr;PACL acl=nullptr;
   return GetSecurityInfo(f,SE_FILE_OBJECT,OWNER_SECURITY_INFORMATION|DACL_SECURITY_INFORMATION,
      &owner,nullptr,&acl,nullptr,&snap.sd)==ERROR_SUCCESS&&trustedFilesystemDescriptor(owner,acl,ancestor);
}
}
