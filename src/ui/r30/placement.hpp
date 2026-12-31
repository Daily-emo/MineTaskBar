#pragma once
#include "placement_policy.hpp"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <thread>
#include <mutex>
#include <optional>
#include <vector>
#include <uiautomationclient.h>
#include <oleauto.h>
#include <windows.h>

namespace taskbar {
struct Placement { HWND shell; POINT origin; SIZE pixels; UINT dpi; };
template<class Interface>
struct ComReference {
    Interface* ptr{};
    ~ComReference(){ if(ptr)ptr->Release(); }
    explicit operator bool() const { return ptr!=nullptr; }
    Interface* operator->() const { return ptr; }
    Interface** output(){ return &ptr; }
};
struct XRange {LONG left,right;};
struct NativeOccupant {HWND window;DWORD pid,thread;XRange rect;};
struct ShellGeometry {
    HWND shell{},notify{};
    RECT bar{},tray{};
    UINT dpi{};
    uint64_t children{};
    bool SameAnchor(ShellGeometry const& other) const noexcept {
        return shell==other.shell&&notify==other.notify&&dpi==other.dpi&&EqualRect(&bar,&other.bar);
    }
    bool operator==(ShellGeometry const& other) const noexcept {
        return SameAnchor(other)&&children==other.children&&EqualRect(&tray,&other.tray);
    }
    explicit operator bool() const noexcept {return shell&&notify&&dpi;}
};
struct ChildWindows {
    DWORD owner{},shellOwner{}; RECT boundary{}; uint64_t geometry{};
    std::vector<XRange>* protectedSlots{};std::vector<NativeOccupant>* neighbors{};
};
inline BOOL CALLBACK ExamineChild(HWND child,LPARAM param){
    auto& values=*reinterpret_cast<ChildWindows*>(param);
    if(!IsWindowVisible(child))return TRUE;
    DWORD owner{};DWORD thread=GetWindowThreadProcessId(child,&owner);
    if(!owner||owner==values.owner||owner==values.shellOwner)return TRUE;
    RECT r{};
    if(!GetWindowRect(child,&r)||r.right<=values.boundary.left||r.left>=values.boundary.right||
       r.bottom<=values.boundary.top||r.top>=values.boundary.bottom||r.right-r.left<4||r.bottom-r.top<7)return TRUE;
    // TrayNotifyWnd and the active XAML task-button group are tracked by their
    // own bounds. Do not invalidate an otherwise current snapshot for a moving,
    // unrelated native Explorer container.
    uint64_t local=1469598103934665603ULL;
    const auto hash=[&](uint64_t v){local=(local^v)*1099511628211ULL;};
    hash(reinterpret_cast<UINT_PTR>(child));hash(owner);
    hash(uint32_t(r.left));hash(uint32_t(r.top));hash(uint32_t(r.right));hash(uint32_t(r.bottom));
    values.geometry+=local;
    if(values.protectedSlots)values.protectedSlots->push_back({r.left,r.right});
    if(values.neighbors)values.neighbors->push_back({child,owner,thread,{r.left,r.right}});
    return TRUE;
}
inline ShellGeometry ReadShellGeometry(std::vector<XRange>* occupied=nullptr,std::vector<NativeOccupant>* peers=nullptr){
    ShellGeometry shape;
    shape.shell=FindWindowW(L"Shell_TrayWnd",nullptr);
    if(!shape.shell||!IsWindowVisible(shape.shell))return {};
    shape.notify=FindWindowExW(shape.shell,nullptr,L"TrayNotifyWnd",nullptr);
    if(!shape.notify||!GetWindowRect(shape.shell,&shape.bar)||!GetWindowRect(shape.notify,&shape.tray))return {};
    shape.dpi=GetDpiForWindow(shape.shell);
    if(!shape.dpi)return {};
    const LONG h=shape.bar.bottom-shape.bar.top,w=shape.bar.right-shape.bar.left;
    if(h<MulDiv(32,shape.dpi,96)||w<=h||shape.tray.left<=shape.bar.left||shape.tray.left>=shape.bar.right)return {};
    DWORD shellPid{};GetWindowThreadProcessId(shape.shell,&shellPid);
    ChildWindows span{GetCurrentProcessId(),shellPid,shape.bar,0,occupied,peers};
    EnumChildWindows(shape.shell,ExamineChild,reinterpret_cast<LPARAM>(&span));
    shape.children=span.geometry;
    return shape;
}

struct Atlas {
    bool valid{};
    std::vector<XRange> fixed;
    ComReference<IUIAutomationElement> repeater;
    RECT envelope{};
};
inline bool VisibleRange(RECT r, RECT bar) { return r.right>r.left+3&&r.bottom>r.top+6&&r.bottom>bar.top&&r.top<bar.bottom; }
inline bool ReadAtlas(IUIAutomation2* automation, ShellGeometry const& shape, Atlas& out) {
    if(!automation||!shape)return false;
    auto const& bar=shape.bar;
    ComReference<IUIAutomationElement> start;
    ComReference<IUIAutomationCacheRequest> cache;
    if(FAILED(automation->CreateCacheRequest(cache.output()))||!cache)return false;
    for(PROPERTYID id:{UIA_AutomationIdPropertyId,UIA_IsOffscreenPropertyId,UIA_ProcessIdPropertyId,UIA_ControlTypePropertyId,UIA_BoundingRectanglePropertyId})
        if(FAILED(cache->AddProperty(id)))return false;
    ComReference<IUIAutomationCondition> cond;
    ComReference<IUIAutomationElementArray> nodes;
    if(FAILED(automation->CreateTrueCondition(cond.output()))||!cond||FAILED(cache->put_TreeFilter(cond.ptr)))return false;
    // Windows 11's shell-owned content bridge hosts the XAML buttons. Scope access
    // to that branch where possible; reading our own WinUI visual tree is unnecessary.
    HWND bridge=FindWindowExW(shape.shell,nullptr,L"Windows.UI.Composition.DesktopWindowContentBridge",nullptr);
    if(FAILED(automation->ElementFromHandle(bridge?bridge:shape.shell,start.output()))||!start||

       FAILED(start->FindAllBuildCache(TreeScope_Descendants,cond.ptr,cache.ptr,nodes.output()))||!nodes)return false;
    int count=0;DWORD shellPid{};GetWindowThreadProcessId(shape.shell,&shellPid);
    if(FAILED(nodes->get_Length(&count))||count<=0||count>5000)return false;
    bool anchor=false;std::vector<XRange> beforeTray;
    for(int i=0;i<count;++i){
        ComReference<IUIAutomationElement> e;
        if(FAILED(nodes->GetElement(i,e.output()))||!e)return false;
        BOOL off=TRUE;int pid=0,kind=0;RECT r{};
        if(FAILED(e->get_CachedProcessId(&pid))||DWORD(pid)!=shellPid)continue;
        if(FAILED(e->get_CachedIsOffscreen(&off))||off||FAILED(e->get_CachedBoundingRectangle(&r))||!VisibleRange(r,bar))continue;
        BSTR id{}; if(SUCCEEDED(e->get_CachedAutomationId(&id))&&id){
            if(wcscmp(id,L"StartButton")==0)anchor=true;
            if(wcscmp(id,L"TaskbarFrameRepeater")==0&&!out.repeater){
                e.ptr->AddRef();out.repeater.ptr=e.ptr;out.envelope=r;
            }
            SysFreeString(id);
        }
        if(FAILED(e->get_CachedControlType(&kind)))return false;
        // The entire notification area is reserved as a single live native rectangle.
        if((kind==UIA_ButtonControlTypeId||kind==UIA_ListItemControlTypeId)&&r.left<shape.tray.left)
            beforeTray.push_back({r.left,r.right});
    }
    if(!anchor)return false;
    out.fixed.swap(beforeTray);out.valid=true;
    return true;
}
struct LayoutSample {
    ShellGeometry geometry{};
    std::vector<XRange> blocked;
    std::optional<Placement> slot;
    ULONGLONG observed{};
    uint64_t revision{};
    std::vector<NativeOccupant> peers;
    bool trusted{};
};
inline std::optional<Placement> ChooseSlot(ShellGeometry const& shape,std::vector<XRange> const& occupied) {
    if(!shape)return {};
    auto const px=[&](LONG n){return MulDiv(n,shape.dpi,96);};
    LONG side=px(8),width=px(212),height=px(32),left=shape.bar.left+side;
    LONG candidate=shape.tray.left-side;
    while(candidate-left>=width){
        LONG cut=candidate;
        for(auto [l,r]:occupied)if(l-side<candidate&&r+side>candidate-width)cut=(std::min)(cut,l-side);
        if(cut==candidate){
            POINT pt{candidate-width,shape.bar.top+((shape.bar.bottom-shape.bar.top)-height)/2};
            if(!ScreenToClient(shape.shell,&pt))return {};
            return Placement{shape.shell,pt,{width,height},shape.dpi};
        }
        candidate=cut;
    }
    return {};
}
inline bool SameSlot(const std::optional<Placement>& a,const std::optional<Placement>& b){
    if(!a||!b)return a.has_value()==b.has_value();
    return a->shell==b->shell&&a->dpi==b->dpi&&a->origin.x==b->origin.x&&a->origin.y==b->origin.y&&a->pixels.cx==b->pixels.cx&&a->pixels.cy==b->pixels.cy;
}
inline bool SafeHere(HWND host, LayoutSample const& now){
    RECT r{};auto const& g=now.geometry;
    if(!g||!host||!now.trusted||GetAncestor(host,GA_PARENT)!=g.shell||!GetWindowRect(host,&r))return false;
    LONG gap=MulDiv(8,g.dpi,96);
    if(r.left<g.bar.left+gap||r.right>g.tray.left-gap||r.top<g.bar.top||r.bottom>g.bar.bottom)return false;
    for(auto [l,h]:now.blocked)if(l-gap<r.right&&h+gap>r.left)return false;
    return true;
}
// A contraction temporarily reserves the corridor in which a *currently
// observed* adjacent window could move. This never grants free space; on an
// expansion, only an observed HWND movement can make its old space available.
struct EdgeGuard {
    std::vector<XRange> reserved; LONG edge{};ULONGLONG until{};
    void Update(ShellGeometry const& old,ShellGeometry const& live,
        std::vector<NativeOccupant> const& oldPeers,std::vector<NativeOccupant> const& peers,ULONGLONG now){
        if(!old.SameAnchor(live)||!live||live.tray.left>edge||now>=until)reserved.clear();
        if(!old.SameAnchor(live)||!live||live.tray.left>=old.tray.left){edge=live.tray.left;return;}
        const LONG delta=live.tray.left-old.tray.left, peerGap=MulDiv(24,live.dpi,96);
        if(!reserved.empty()){for(auto& x:reserved)x.left=(std::max)(live.bar.left,x.left+delta);until=now+350;}
        for(auto const& was:oldPeers){
            if(was.rect.right>old.tray.left||was.rect.right<old.tray.left-peerGap||was.rect.right-was.rect.left<MulDiv(80,live.dpi,96))continue;
            auto it=std::find_if(peers.begin(),peers.end(),[&](auto const& peer){return peer.window==was.window&&peer.pid==was.pid;});
            if(it==peers.end()||it->rect.left<=was.rect.left+delta)continue;
            reserved.push_back({was.rect.left+delta,(std::max)(it->rect.right,was.rect.right)});
            until=now+350;
        }
        edge=live.tray.left;
    }
};
inline bool RefreshNative(LayoutSample& previous){
    std::vector<XRange> blocked;
    std::vector<NativeOccupant> peers;
    const auto current=ReadShellGeometry(&blocked,&peers);
    if(!current||!current.SameAnchor(previous.geometry))return false;
    if(current==previous.geometry)return true;
    EdgeGuard guard;
    guard.Update(previous.geometry,current,previous.peers,peers,GetTickCount64());
    previous.blocked.insert(previous.blocked.end(),blocked.begin(),blocked.end());
    previous.blocked.insert(previous.blocked.end(),guard.reserved.begin(),guard.reserved.end());
    previous.slot=previous.trusted?ChooseSlot(current,previous.blocked):std::nullopt;
    previous.geometry=current;
    return true;
}
struct EventTap {
    struct PeerTap { HWND window; DWORD pid,thread; HWINEVENTHOOK hook; };
    HWND shell{};DWORD pid{};HWINEVENTHOOK tree{},move{};
    std::vector<PeerTap> monitored;
    bool dirty{},peerMove{}; ULONGLONG events{};
    static inline thread_local EventTap* local=nullptr;
    static void CALLBACK Got(HWINEVENTHOOK hook,DWORD event,HWND hwnd,LONG obj,LONG child,DWORD,DWORD){
        auto p=local;if(!p||!hwnd||!p->shell||(obj!=OBJID_CLIENT&&obj!=OBJID_WINDOW))return;
        if(hook!=p->tree&&hook!=p->move){
            if(obj!=OBJID_WINDOW||child!=CHILDID_SELF)return;
            for(auto const& watched:p->monitored)if(watched.hook==hook&&watched.window==hwnd&&IsChild(p->shell,hwnd)){
                p->peerMove=true;++p->events;return;
            }
            return;
        }
        if(hwnd!=p->shell&&!IsChild(p->shell,hwnd))return;
        if(event==EVENT_OBJECT_LOCATIONCHANGE||event==EVENT_OBJECT_CREATE||event==EVENT_OBJECT_DESTROY||
           event==EVENT_OBJECT_SHOW||event==EVENT_OBJECT_HIDE||event==EVENT_OBJECT_REORDER){p->dirty=true;++p->events;}
    }
    void Update(HWND hwnd){
        DWORD process{};if(hwnd)GetWindowThreadProcessId(hwnd,&process);
        if(hwnd==shell&&pid==process)return;
        Reset();shell=hwnd;pid=process;local=this;
        if(!shell||!pid)return;
        tree=SetWinEventHook(EVENT_OBJECT_CREATE,EVENT_OBJECT_REORDER,nullptr,Got,pid,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
        move=SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE,EVENT_OBJECT_LOCATIONCHANGE,nullptr,Got,pid,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    }
    void Neighbors(std::vector<NativeOccupant> const& peers){
        const auto relevant=[](auto const& p){return p.pid&&p.thread&&p.rect.right-p.rect.left>=40;};
        for(size_t i=0;i<monitored.size();){
            auto const& old=monitored[i];
            if(std::none_of(peers.begin(),peers.end(),[&](auto const& p){return relevant(p)&&old.window==p.window&&old.pid==p.pid&&old.thread==p.thread;})){
                if(old.hook)UnhookWinEvent(old.hook);monitored.erase(monitored.begin()+i);
            }else ++i;
        }
        for(auto const& p:peers){
            if(monitored.size()>=12)break;
            if(!relevant(p)||std::any_of(monitored.begin(),monitored.end(),[&](auto const& old){return old.window==p.window;}))continue;
            HWINEVENTHOOK h=SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE,EVENT_OBJECT_LOCATIONCHANGE,nullptr,Got,p.pid,p.thread,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
            monitored.push_back({p.window,p.pid,p.thread,h});
        }
    }
    void Reset(){
        for(auto const& w:monitored)if(w.hook)UnhookWinEvent(w.hook);
        monitored.clear();dirty=peerMove=false;
        if(tree)UnhookWinEvent(tree);if(move)UnhookWinEvent(move);tree=move=nullptr;shell=nullptr;pid=0;
        if(local==this)local=nullptr;
    }
    ~EventTap(){Reset();}
};
class PositionTracker {
    HANDLE stop_{},force_{},notify_{};std::thread worker_;std::mutex lock_;LayoutSample snapshot_;bool pending_{};
    bool retryQueued_{};
    void Publish(LayoutSample&& now,bool force=false) {
        std::lock_guard g(lock_);
        bool changed=!SameSlot(snapshot_.slot,now.slot)||!(snapshot_.geometry==now.geometry);
        now.revision=snapshot_.revision+1;
        if(force||!now.geometry)retryQueued_=false;
        // A repeated empty shell must not bounce a Retry back to the UI.
        const bool signal=placement_policy::shouldNotify(now.revision==1,changed,force,now.slot.has_value());
        snapshot_=std::move(now);
        if(signal&&!pending_){pending_=true;if(notify_)SetEvent(notify_);}
    }
    void Loop(){
        if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return;
        try{Work();}catch(...){Publish(LayoutSample{});}
        CoUninitialize();
    }
    void Work(){
        ComReference<IUIAutomation2> automation;
        constexpr GUID cls={0xe22ad333,0xb25f,0x460c,{0x83,0xd0,0x05,0x81,0x10,0x73,0x95,0xc9}};
        if(FAILED(CoCreateInstance(cls,nullptr,CLSCTX_INPROC_SERVER,__uuidof(IUIAutomation2),reinterpret_cast<void**>(automation.output())))||!automation){Publish(LayoutSample{});return;}
        automation->put_ConnectionTimeout(400);automation->put_TransactionTimeout(650);
        EventTap tap;ShellGeometry last{};std::vector<NativeOccupant> lastPeers;EdgeGuard guard;std::unique_ptr<Atlas> atlas;
        using placement_policy::Inventory;
        placement_policy::Schedule schedule;
        ULONGLONG knownAt=0;
        HANDLE wait[]{stop_,force_};
        const auto collectEvents=[&]{
            schedule.event(tap.dirty,tap.peerMove);
            tap.dirty=tap.peerMove=false;
        };
        const auto read=[&]{
            LayoutSample s;
            s.geometry=ReadShellGeometry(&s.blocked,&s.peers);
            ULONGLONG now=GetTickCount64();tap.Update(s.geometry.shell);tap.Neighbors(s.peers);
            const bool changed=!s.geometry.SameAnchor(last);
            const bool moved=last&&!changed&&last.tray.left!=s.geometry.tray.left;
            guard.Update(last,s.geometry,lastPeers,s.peers,now);
            schedule.native(now,bool(s.geometry),changed,moved,!tap.tree||!tap.move||!s.peers.empty(),
                            guard.reserved.empty()?0:guard.until);
            last=s.geometry;lastPeers=s.peers;
            s.blocked.insert(s.blocked.end(),guard.reserved.begin(),guard.reserved.end());
            return s;
        };
        const auto currentEnvelope=[&](Atlas const& a,LayoutSample const& s,RECT& box){
            return a.repeater&&SUCCEEDED(a.repeater->get_CurrentBoundingRectangle(&box))&&VisibleRange(box,s.geometry.bar);
        };
        const auto fill=[&](LayoutSample& s,Atlas const& a,RECT const* envelope){
            s.trusted=true;
            if(envelope){
                s.blocked.push_back({envelope->left,envelope->right});
                // Until the full inventory settles, don't release the area of
                // previously observed buttons in an animating envelope.
                s.blocked.push_back({a.envelope.left,a.envelope.right});
            }
            s.blocked.insert(s.blocked.end(),a.fixed.begin(),a.fixed.end());
            s.slot=ChooseSlot(s.geometry,s.blocked);
        };
        for(;;){
            if(WaitForSingleObject(stop_,0)==WAIT_OBJECT_0)return;
            MSG message{};
            for(unsigned i=0;i<32&&PeekMessageW(&message,nullptr,0,0,PM_REMOVE);++i){
                if(message.message==WM_QUIT)return;
                TranslateMessage(&message);DispatchMessageW(&message);
            }
            collectEvents();
            const auto probe=schedule.begin(GetTickCount64());
            if(probe.run){
                const auto before=last;
                auto s=read();
                if(!s.geometry.SameAnchor(before)||!s.geometry)atlas.reset();
                RECT box{};
                const bool haveEnvelope=atlas&&currentEnvelope(*atlas,s,box);
                const bool changedEnvelope=atlas&&atlas->repeater&&(!haveEnvelope||!EqualRect(&box,&atlas->envelope));
                // Checking the read-only native geometry and cached raw peer before
                // doing IPC-heavy enumeration removes latency on adjacent widgets.
                const auto now=GetTickCount64();
                const auto expires=knownAt+placement_policy::Schedule::cacheLifetime;
                const bool fastTrusted=s.geometry&&atlas&&atlas->valid&&haveEnvelope&&now<expires;
                const auto basis=s.geometry;
                if(fastTrusted){
                    fill(s,*atlas,&box);s.observed=GetTickCount64();Publish(std::move(s),probe.force);
                    schedule.expireAt(expires);
                }
                if(schedule.scan(now,changedEnvelope)){
                    auto next=std::make_unique<Atlas>();
                    const bool ok=ReadAtlas(automation.ptr,basis,*next);
                    auto fresh=read();
                    const bool same=basis.SameAnchor(fresh.geometry);
                    if(!same)atlas.reset(); // read() has scheduled the new anchor independently
                    if(ok&&same){
                        RECT newest{};
                        const bool current=next->repeater&&currentEnvelope(*next,fresh,newest);
                        if(!next->repeater||current){
                            knownAt=GetTickCount64();
                            schedule.scanned(knownAt,current?Inventory::Anchored:Inventory::Legacy);
                            fill(fresh,*next,current?&newest:nullptr);
                            atlas=std::move(next);
                        }
                    }
                    if(!fresh.trusted&&same){
                        schedule.scanned(GetTickCount64(),Inventory::Failed);
                        RECT reliable{};
                        if(atlas&&currentEnvelope(*atlas,fresh,reliable)&&GetTickCount64()<expires){
                            fill(fresh,*atlas,&reliable);
                            schedule.expireAt(expires);
                        }else atlas.reset();
                    }
                    fresh.observed=GetTickCount64();Publish(std::move(fresh),probe.force&&!fastTrusted);
                }else if(!fastTrusted){
                    // Older Explorer layouts without a repeater still use the last
                    // complete inventory only while native geometry remains unchanged.
                    if(s.geometry&&atlas&&atlas->valid&&!atlas->repeater){
                        if(before==s.geometry)fill(s,*atlas,nullptr);
                        else atlas.reset();
                    }
                    s.observed=GetTickCount64();Publish(std::move(s),probe.force);
                }
            }
            // A synchronous UIA call can dispatch hooks before the next queue drain.
            collectEvents();
            // No periodic high-resolution timer. Native events interrupt this bounded wait.
            const DWORD timeout=DWORD(schedule.wait(GetTickCount64()));
            DWORD rv=MsgWaitForMultipleObjectsEx(2,wait,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if(rv==WAIT_OBJECT_0||rv==WAIT_FAILED)return;
            if(rv==WAIT_OBJECT_0+1)schedule.request();
        }
    }
public:
    PositionTracker()=default;PositionTracker(PositionTracker const&)=delete;
    ~PositionTracker(){Stop();}
    void Start(HANDLE wake=nullptr){if(worker_.joinable())return;notify_=wake;
        stop_=CreateEventW(nullptr,TRUE,FALSE,nullptr);force_=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!stop_||!force_){Stop();return;}worker_=std::thread([this]{Loop();});}
    void Stop(){if(stop_)SetEvent(stop_);if(worker_.joinable())worker_.join();
        if(stop_)CloseHandle(stop_);if(force_)CloseHandle(force_);stop_=force_=notify_=nullptr;}
    bool Take(LayoutSample& result){
        std::lock_guard g(lock_);if(!pending_)return false;result=snapshot_;pending_=false;return true;}
    bool Latest(LayoutSample& result){
        std::lock_guard g(lock_);if(!snapshot_.revision)return false;result=snapshot_;return true;}
    void Retry(){
        std::lock_guard g(lock_);
        if(force_&&snapshot_.geometry&&!retryQueued_)retryQueued_=SetEvent(force_)!=FALSE;
    }
};

inline bool AttachOwned(HWND own,const Placement& slot){
    if(!own||!IsWindow(own)||!slot.shell||!IsWindow(slot.shell))return false;
    DWORD id{};GetWindowThreadProcessId(own,&id);
    if(id!=GetCurrentProcessId())return false;
    if(GetParent(own)!=slot.shell){
        LONG_PTR flags=GetWindowLongPtrW(own,GWL_STYLE);
        SetWindowLongPtrW(own,GWL_STYLE,(flags&~WS_POPUP)|WS_CHILD|WS_CLIPCHILDREN);
        SetLastError(0);
        if(!SetParent(own,slot.shell)&&GetLastError()!=0){
            SetWindowLongPtrW(own,GWL_STYLE,flags);
            return false;
        }
    }
    if(GetParent(own)!=slot.shell)return false;
    RECT old{};POINT onScreen=slot.origin;
    if(IsWindowVisible(own)&&GetWindowRect(own,&old)&&ClientToScreen(slot.shell,&onScreen)&&
       old.left==onScreen.x&&old.top==onScreen.y&&old.right-old.left==slot.pixels.cx&&old.bottom-old.top==slot.pixels.cy)return true;
    return SetWindowPos(own,nullptr,slot.origin.x,slot.origin.y,slot.pixels.cx,slot.pixels.cy,
         SWP_NOACTIVATE|SWP_NOZORDER|SWP_SHOWWINDOW);
}
}
