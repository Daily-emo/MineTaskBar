// Small mount-manager subset of Henry++ routine. Same request, limits and order;
// reject inconsistent output lengths before parsing and always use the same heap.
static void _r_mem_free(void* p) { HeapFree(GetProcessHeap(),0,p); }
static NTSTATUS _r_fs_flushfile(HANDLE h) {
    IO_STATUS_BLOCK io={0}; return NtFlushBuffersFile(h,&io);
}
static NTSTATUS _r_fs_getvolumemountpoints(HANDLE h, PMOUNTMGR_MOUNT_POINTS* out) {
    MOUNTMGR_MOUNT_POINT query={0};
    ULONG size=0x800;
    *out=NULL;
    for(unsigned attempt=0; attempt<16; ++attempt) {
        IO_STATUS_BLOCK io={0};
        PMOUNTMGR_MOUNT_POINTS p=HeapAlloc(GetProcessHeap(),HEAP_ZERO_MEMORY,size);
        if(!p) return STATUS_INSUFFICIENT_RESOURCES;
        NTSTATUS rc=NtDeviceIoControlFile(h,NULL,NULL,NULL,&io,IOCTL_MOUNTMGR_QUERY_POINTS,&query,sizeof(query),p,size);
        // NtCreateFile opens synchronous handles; do not interpret pending as completed.
        if(rc==STATUS_PENDING) {
            DWORD wait=WaitForSingleObject(h,INFINITE);
            rc=(wait==WAIT_OBJECT_0)?io.Status:STATUS_UNSUCCESSFUL;
        }
        if(NT_SUCCESS(rc)) {
            if(io.Information>=FIELD_OFFSET(MOUNTMGR_MOUNT_POINTS,MountPoints) &&
               io.Information<=size && p->Size<=io.Information &&
               p->Size>=FIELD_OFFSET(MOUNTMGR_MOUNT_POINTS,MountPoints)) {
                *out=p; return rc;
            }
            rc=STATUS_INVALID_BUFFER_SIZE;
        }
        ULONG next=p->Size;
        _r_mem_free(p);
        if(rc!=STATUS_BUFFER_OVERFLOW) return rc;
        if(next<=size || next>0x10000000) return STATUS_INSUFFICIENT_RESOURCES;
        size=next;
    }
    return STATUS_BUFFER_OVERFLOW;
}
