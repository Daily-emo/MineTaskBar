// Native interfaces/structures from RamCleaner / Henry++ routine (GPLv3).
#pragma once
#define WIN32_NO_STATUS
#include <windows.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <winternl.h>
#include <winioctl.h>
#include <stdint.h>
#ifndef NT_SUCCESS
#define NT_SUCCESS(x) ((NTSTATUS)(x)>=0)
#endif
NTSYSAPI NTSTATUS NTAPI NtSetSystemInformation(ULONG, PVOID, ULONG);
NTSYSAPI NTSTATUS NTAPI NtFlushBuffersFile(HANDLE, PIO_STATUS_BLOCK);
NTSYSAPI NTSTATUS NTAPI RtlGetVersion(PRTL_OSVERSIONINFOW);
typedef ULONG SYSTEM_MEMORY_LIST_COMMAND;
enum {SystemMemoryListInformation=80, SystemFileCacheInformationEx=81,
      SystemCombinePhysicalMemoryInformation=130, SystemRegistryReconciliationInformation=155};
enum {MemoryEmptyWorkingSets=2, MemoryPurgeLowPriorityStandbyList=5};

#define PTR_ADD_OFFSET(p,n) ((void*)((BYTE*)(p)+(n)))
#define MOUNTMGR_DEVICE_NAME L"\\Device\\MountPointManager"
#define IOCTL_MOUNTMGR_QUERY_POINTS CTL_CODE(0x6D, 2, METHOD_BUFFERED, FILE_ANY_ACCESS)
typedef struct _SYSTEM_FILECACHE_INFORMATION
{
	ULONG_PTR CurrentSize;
	ULONG_PTR PeakSize;
	ULONG PageFaultCount;
	ULONG_PTR MinimumWorkingSet;
	ULONG_PTR MaximumWorkingSet;
	ULONG_PTR CurrentSizeIncludingTransitionInPages;
	ULONG_PTR PeakSizeIncludingTransitionInPages;
	ULONG TransitionRePurposeCount;
	ULONG Flags;
} SYSTEM_FILECACHE_INFORMATION, *PSYSTEM_FILECACHE_INFORMATION;
typedef struct _MEMORY_COMBINE_INFORMATION_EX
{
	HANDLE Handle;
	ULONG_PTR PagesCombined;
	ULONG Flags;
} MEMORY_COMBINE_INFORMATION_EX, *PMEMORY_COMBINE_INFORMATION_EX;
typedef struct _MOUNTMGR_MOUNT_POINT
{
	ULONG SymbolicLinkNameOffset;
	USHORT SymbolicLinkNameLength;
	USHORT Reserved1;
	ULONG UniqueIdOffset;
	USHORT UniqueIdLength;
	USHORT Reserved2;
	ULONG DeviceNameOffset;
	USHORT DeviceNameLength;
	USHORT Reserved3;
} MOUNTMGR_MOUNT_POINT, *PMOUNTMGR_MOUNT_POINT;
typedef struct _MOUNTMGR_MOUNT_POINTS
{
	ULONG Size;
	ULONG NumberOfMountPoints;
	_Field_size_ (NumberOfMountPoints) MOUNTMGR_MOUNT_POINT MountPoints[1];
} MOUNTMGR_MOUNT_POINTS, *PMOUNTMGR_MOUNT_POINTS;
#define MOUNTMGR_IS_VOLUME_NAME(s) ( \
	((s)->Length == 96 || ((s)->Length == 98 && (s)->Buffer[48] == '\\')) && \
	(s)->Buffer[0] == '\\' && \
	((s)->Buffer[1] == '?' || (s)->Buffer[1] == '\\') && \
	(s)->Buffer[2] == '?' && \
	(s)->Buffer[3] == '\\' && \
	(s)->Buffer[4] == 'V' && \
	(s)->Buffer[5] == 'o' && \
	(s)->Buffer[6] == 'l' && \
	(s)->Buffer[7] == 'u' && \
	(s)->Buffer[8] == 'm' && \
	(s)->Buffer[9] == 'e' && \
	(s)->Buffer[10] == '{' && \
	(s)->Buffer[19] == '-' && \
	(s)->Buffer[24] == '-' && \
	(s)->Buffer[29] == '-' && \
	(s)->Buffer[34] == '-' && \
	(s)->Buffer[47] == '}')
