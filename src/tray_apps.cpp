#include "tray_apps.h"

#include <uiautomation.h>
#include <cstring>
#include <deque>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace dx {
namespace {
constexpr size_t maxItems=48;
constexpr DWORD scanSpacing=150;
constexpr DWORD visibleTrayRefresh=15000, visibleOverflowRefresh=2500;
constexpr wchar_t trayIconId[]=L"NotifyItemIcon";

BITMAPINFO bitmapInfo(int width,int height){
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=width;
    info.bmiHeader.biHeight=-height;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    info.bmiHeader.biCompression=BI_RGB;
    return info;
}
}

TrayIcon::TrayIcon(int width,int height,std::vector<std::uint32_t> pixels):
    width_(width),height_(height),pixels_(std::move(pixels)){
    void* bits{};
    const auto info=bitmapInfo(width_,height_);
    bitmap_=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(bits)std::memcpy(bits,pixels_.data(),pixels_.size()*sizeof(pixels_[0]));
}
TrayIcon::~TrayIcon(){if(bitmap_)DeleteObject(bitmap_);}
bool TrayIcon::sameImage(const TrayIcon& other) const{
    return width_==other.width_&&height_==other.height_&&pixels_==other.pixels_;
}
void TrayIcon::draw(HDC target,RECT bounds) const{
    if(!bitmap_||width(bounds)<=0||height(bounds)<=0)return;
    const auto source=CreateCompatibleDC(target);
    if(!source)return;
    if(const auto previous=SelectObject(source,bitmap_);previous&&previous!=HGDI_ERROR){
        AlphaBlend(target,bounds.left,bounds.top,width(bounds),height(bounds),
            source,0,0,width_,height_,BLENDFUNCTION{AC_SRC_OVER,0,255,AC_SRC_ALPHA});
        SelectObject(source,previous);
    }
    DeleteDC(source);
}

struct TrayWorkerState {
    TrayWorkerState(HWND window,UINT message):owner(window),changed(message),
        wake(CreateEventW(nullptr,FALSE,FALSE,nullptr)){}
    ~TrayWorkerState(){if(wake)CloseHandle(wake);}

    void refresh(){
        std::lock_guard lock(mutex);
        if(owner){scan=true;SetEvent(wake);}
    }
    void post(WPARAM actionFailed=0){
        if(owner)PostMessageW(owner,changed,actionFailed,0);
    }

    mutable std::mutex mutex;
    HWND owner{};
    UINT changed{};
    HANDLE wake{};
    bool scan=true,quit{},workerFailed{};
    unsigned long long generation{};
    std::deque<TrayItem> actions;
    std::shared_ptr<const TraySnapshot> snapshot;
};

namespace {
bool sameSnapshot(const TraySnapshot& before,const TraySnapshot& after){
    if(before.available!=after.available||before.items.size()!=after.items.size())return false;
    for(size_t i=0;i<before.items.size();++i){
        const auto& a=before.items[i];const auto& b=after.items[i];
        if(a.id!=b.id||a.source!=b.source||a.name!=b.name||a.help!=b.help||a.invokable!=b.invokable||
            bool(a.icon)!=bool(b.icon)||(a.icon&&!a.icon->sameImage(*b.icon)))return false;
    }
    return true;
}

bool windowClass(HWND window,const wchar_t* expected){
    wchar_t value[80]{};
    return window&&GetClassNameW(window,value,static_cast<int>(std::size(value)))>0&&
        wcscmp(value,expected)==0;
}
bool isOverflow(HWND window){
    return windowClass(window,L"TopLevelWindowForOverflowXamlIsland")||
        windowClass(window,L"NotifyIconOverflowWindow");
}
DWORD windowProcess(HWND window){
    DWORD process{};if(window)GetWindowThreadProcessId(window,&process);return process;
}

thread_local TrayWorkerState* eventWorker{};
void CALLBACK shellWindowEvent(HWINEVENTHOOK,DWORD,HWND hwnd,LONG object,LONG child,DWORD,DWORD){
    if(eventWorker&&object==OBJID_WINDOW&&child==CHILDID_SELF&&
       (isOverflow(hwnd)||windowClass(hwnd,L"Shell_TrayWnd")))eventWorker->refresh();
}

class AutomationEvents final:public IUIAutomationStructureChangedEventHandler,
    public IUIAutomationPropertyChangedEventHandler{
public:
    explicit AutomationEvents(std::weak_ptr<TrayWorkerState> worker):worker_(std::move(worker)){}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** object) override{
        if(!object)return E_POINTER;
        *object=nullptr;
        if(iid==IID_IUnknown||iid==IID_IUIAutomationStructureChangedEventHandler)
            *object=static_cast<IUIAutomationStructureChangedEventHandler*>(this);
        else if(iid==IID_IUIAutomationPropertyChangedEventHandler)
            *object=static_cast<IUIAutomationPropertyChangedEventHandler*>(this);
        if(!*object)return E_NOINTERFACE;
        AddRef();return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return InterlockedIncrement(&references_);}
    ULONG STDMETHODCALLTYPE Release() override{
        const auto remaining=InterlockedDecrement(&references_);
        if(!remaining)delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE HandleStructureChangedEvent(IUIAutomationElement*,StructureChangeType,SAFEARRAY*) override{
        if(const auto worker=worker_.lock())worker->refresh();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE HandlePropertyChangedEvent(IUIAutomationElement* sender,PROPERTYID,VARIANT) override{
        BSTR id{};
        if(sender&&SUCCEEDED(sender->get_CachedAutomationId(&id))&&id&&wcscmp(id,trayIconId)==0){
            if(const auto worker=worker_.lock())worker->refresh();
        }
        SysFreeString(id);
        return S_OK;
    }
private:
    LONG references_=1;
    std::weak_ptr<TrayWorkerState> worker_;
};

std::vector<int> runtimeId(IUIAutomationElement& element){
    SAFEARRAY* raw{};
    if(FAILED(element.GetRuntimeId(&raw))||!raw)return {};
    const std::unique_ptr<SAFEARRAY,decltype(&SafeArrayDestroy)> data(raw,SafeArrayDestroy);
    LONG low{},high{};
    if(FAILED(SafeArrayGetLBound(raw,1,&low))||FAILED(SafeArrayGetUBound(raw,1,&high))||
        high<low||high-low>64)return {};
    std::vector<int> result;
    for(LONG i=low;i<=high;++i){
        int part{};
        if(FAILED(SafeArrayGetElement(raw,&i,&part)))return {};
        result.push_back(part);
    }
    return result;
}

std::wstring elementString(IUIAutomationElement& element,HRESULT(STDMETHODCALLTYPE IUIAutomationElement::*get)(BSTR*)){
    BSTR value{};
    (element.*get)(&value);
    const std::unique_ptr<wchar_t,decltype(&SysFreeString)> owner(value,SysFreeString);
    return value?std::wstring(value,SysStringLen(value)):std::wstring{};
}

int colorDistance(std::uint32_t a,std::uint32_t b){
    const auto channel=[a,b](unsigned shift){
        return std::abs(int((a>>shift)&255)-int((b>>shift)&255));
    };
    return std::max({channel(0),channel(8),channel(16)});
}

class WindowImage {
public:
    explicit WindowImage(HWND window){
        if(IsHungAppWindow(window)||!GetWindowRect(window,&bounds_)||width(bounds_)<=0||height(bounds_)<=0||
            width(bounds_)>16384||height(bounds_)>4096||
            size_t(width(bounds_))*size_t(height(bounds_))>4*1024*1024)return;
        dc_=CreateCompatibleDC(nullptr);
        if(!dc_)return;
        void* bits{};
        const auto info=bitmapInfo(width(bounds_),height(bounds_));
        bitmap_=CreateDIBSection(dc_,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!bitmap_||!bits)return;
        previous_=SelectObject(dc_,bitmap_);
        if(!previous_||previous_==HGDI_ERROR)return;
        pixels_=static_cast<const std::uint32_t*>(bits);
        if(!PrintWindow(window,dc_,PW_RENDERFULLCONTENT))pixels_=nullptr;
    }
    WindowImage(const WindowImage&)=delete;
    WindowImage& operator=(const WindowImage&)=delete;
    ~WindowImage(){
        if(previous_&&previous_!=HGDI_ERROR)SelectObject(dc_,previous_);
        if(bitmap_)DeleteObject(bitmap_);
        if(dc_)DeleteDC(dc_);
    }
    std::shared_ptr<const TrayIcon> crop(RECT area) const{
        if(!pixels_||!contains(bounds_,area)||width(area)<8||height(area)<8||
            width(area)>128||height(area)>128)return {};
        const auto pixel=[&](int x,int y){
            return pixels_[size_t(y-bounds_.top)*size_t(width(bounds_))+size_t(x-bounds_.left)]&0x00ffffff;
        };
        const auto first=pixel(area.left,area.top);
        const RECT surround{area.left-1,area.top-1,area.right+1,area.bottom+1};
        const bool haveSurround=contains(bounds_,surround);
        const auto background=haveSurround?pixel(area.left-1,area.top-1):first;
        const bool uniform=haveSurround&&colorDistance(background,pixel(area.right,area.top-1))<=10&&
            colorDistance(background,pixel(area.left-1,area.bottom))<=10&&
            colorDistance(background,pixel(area.right,area.bottom))<=10;
        std::vector<std::uint32_t> result;
        result.reserve(size_t(width(area))*size_t(height(area)));
        bool hasImage=false;
        for(int y=area.top;y<area.bottom;++y)for(int x=area.left;x<area.right;++x){
            const auto color=pixel(x,y);
            if(colorDistance(first,color)>5)hasImage=true;
            result.push_back(uniform&&colorDistance(background,color)<=5?0:0xff000000|color);
        }
        if(!hasImage)return {};
        auto icon=std::make_shared<TrayIcon>(width(area),height(area),std::move(result));
        return icon->valid()?icon:nullptr;
    }
private:
    static bool contains(RECT outer,RECT inner){
        return inner.left>=outer.left&&inner.top>=outer.top&&inner.right<=outer.right&&inner.bottom<=outer.bottom;
    }
    RECT bounds_{};
    HDC dc_{};
    HBITMAP bitmap_{};
    HGDIOBJ previous_{};
    const std::uint32_t* pixels_{};
};

struct AutomationRoot {
    HWND hwnd{};
    ComPtr<IUIAutomationElement> element;
};

class TrayReader {
public:
    explicit TrayReader(const std::shared_ptr<TrayWorkerState>& state){
        if(FAILED(CoCreateInstance(CLSID_CUIAutomation8,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&automation_))))return;
        ComPtr<IUIAutomation2> settings;
        if(SUCCEEDED(automation_.As(&settings))){
            settings->put_ConnectionTimeout(500);
            settings->put_TransactionTimeout(1200);
        }
        events_.Attach(new AutomationEvents(state));
        VARIANT value{};
        value.vt=VT_BSTR;
        value.bstrVal=SysAllocString(trayIconId);
        if(value.bstrVal)automation_->CreatePropertyCondition(UIA_AutomationIdPropertyId,value,&trayCondition_);
        VariantClear(&value);
        value.vt=VT_I4;
        value.lVal=UIA_ImageControlTypeId;
        automation_->CreatePropertyCondition(UIA_ControlTypePropertyId,value,&imageCondition_);
        if(SUCCEEDED(automation_->CreateCacheRequest(&properties_))){
            properties_->AddProperty(UIA_NamePropertyId);
            properties_->AddProperty(UIA_HelpTextPropertyId);
            properties_->AddProperty(UIA_IsEnabledPropertyId);
            properties_->AddProperty(UIA_IsOffscreenPropertyId);
            properties_->AddProperty(UIA_IsInvokePatternAvailablePropertyId);
            properties_->AddProperty(UIA_BoundingRectanglePropertyId);
        }
        if(SUCCEEDED(automation_->CreateCacheRequest(&eventCache_)))eventCache_->AddProperty(UIA_AutomationIdPropertyId);
    }
    ~TrayReader(){
        if(automation_)automation_->RemoveAllEventHandlers();
        if(hook_)UnhookWinEvent(hook_);
    }

    TraySnapshot scan(){
        TraySnapshot result;
        if(!trayCondition_||!properties_)return result;
        reconnect();
        read(primary_,result);
        read(overflow_,result);
        return result;
    }

    DWORD refreshInterval() const {
        if(IsWindowVisible(overflow_.hwnd))return visibleOverflowRefresh;
        return IsWindowVisible(primary_.hwnd)?visibleTrayRefresh:0;
    }

    bool invoke(const TrayItem& item,const TrayWorkerState& state,unsigned long long generation){
        if(!trayCondition_||!properties_||!item.invokable||item.id.empty())return false;
        reconnect();
        const auto& root=item.source==primary_.hwnd?primary_:overflow_;
        if(item.source!=root.hwnd||!root.element||!IsWindowVisible(root.hwnd))return false;
        const auto values=findIcons(root);
        if(!values)return false;
        int count{};
        if(FAILED(values->get_Length(&count)))return false;
        for(int i=0;i<count&&i<static_cast<int>(maxItems);++i){
            ComPtr<IUIAutomationElement> element;
            if(FAILED(values->GetElement(i,&element))||!element||runtimeId(*element.Get())!=item.id)continue;
            if(elementString(*element.Get(),&IUIAutomationElement::get_CachedName)!=item.name)return false;
            BOOL enabled{},offscreen=TRUE;
            if(FAILED(element->get_CurrentIsEnabled(&enabled))||!enabled||
                FAILED(element->get_CurrentIsOffscreen(&offscreen))||offscreen)return false;
            ComPtr<IUIAutomationInvokePattern> pattern;
            if(FAILED(element->GetCurrentPatternAs(UIA_InvokePatternId,IID_PPV_ARGS(&pattern)))||!pattern)return false;
            {
                std::lock_guard lock(state.mutex);
                if(!state.owner||state.generation!=generation)return false;
            }
            return SUCCEEDED(pattern->Invoke());
        }
        return false;
    }

private:
    void connect(AutomationRoot& root,HWND hwnd){
        if(hwnd==root.hwnd&&root.element)return;
        if(root.element){
            automation_->RemoveStructureChangedEventHandler(root.element.Get(),events_.Get());
            automation_->RemovePropertyChangedEventHandler(root.element.Get(),events_.Get());
            root.element.Reset();
        }
        root.hwnd=hwnd;
        if(!hwnd||FAILED(automation_->ElementFromHandle(hwnd,&root.element))||!root.element)return;
        automation_->AddStructureChangedEventHandler(root.element.Get(),TreeScope_Subtree,nullptr,events_.Get());
        PROPERTYID properties[]={UIA_NamePropertyId,UIA_HelpTextPropertyId,
            UIA_IsEnabledPropertyId,UIA_IsOffscreenPropertyId};
        automation_->AddPropertyChangedEventHandlerNativeArray(root.element.Get(),TreeScope_Subtree,
            eventCache_.Get(),events_.Get(),properties,static_cast<int>(std::size(properties)));
    }

    void reconnect(){
        const DWORD explorer=windowProcess(GetShellWindow());
        HWND primary=FindWindowW(L"Shell_TrayWnd",nullptr);
        if(!explorer||windowProcess(primary)!=explorer)primary=nullptr;
        if(explorer!=explorer_){
            if(hook_)UnhookWinEvent(hook_);
            explorer_=explorer;
            hook_=explorer?SetWinEventHook(EVENT_OBJECT_SHOW,EVENT_OBJECT_HIDE,nullptr,shellWindowEvent,
                explorer,0,WINEVENT_OUTOFCONTEXT):nullptr;
        }
        HWND overflow=FindWindowW(L"TopLevelWindowForOverflowXamlIsland",nullptr);
        if(!IsWindowVisible(overflow))overflow=FindWindowW(L"NotifyIconOverflowWindow",nullptr);
        if(!IsWindowVisible(overflow)||!explorer||windowProcess(overflow)!=explorer)overflow=nullptr;
        connect(primary_,primary);
        connect(overflow_,overflow);
    }

    ComPtr<IUIAutomationElementArray> findIcons(const AutomationRoot& root) const{
        ComPtr<IUIAutomationElementArray> values;
        if(root.element)root.element->FindAllBuildCache(TreeScope_Descendants,trayCondition_.Get(),properties_.Get(),&values);
        return values;
    }

    std::optional<RECT> imageBounds(IUIAutomationElement& element) const{
        ComPtr<IUIAutomationElement> image;
        RECT imageRect{},buttonRect{};
        if(!imageCondition_||FAILED(element.FindFirst(TreeScope_Children,imageCondition_.Get(),&image))||
            !image||FAILED(image->get_CurrentBoundingRectangle(&imageRect))||
            FAILED(element.get_CurrentBoundingRectangle(&buttonRect))||
            imageRect.left<buttonRect.left||imageRect.top<buttonRect.top||
            imageRect.right>buttonRect.right||imageRect.bottom>buttonRect.bottom||
            width(imageRect)<=0||height(imageRect)<=0)return {};
        return imageRect;
    }

    void read(const AutomationRoot& root,TraySnapshot& result) const{
        const auto entries=findIcons(root);
        if(!entries)return;
        int count{};
        if(FAILED(entries->get_Length(&count)))return;
        result.available=true;
        struct CropCandidate {
            ComPtr<IUIAutomationElement> element;
            RECT bounds;
            size_t item;
        };
        std::vector<CropCandidate> candidates;
        for(int i=0;i<count&&result.items.size()<maxItems;++i){
            ComPtr<IUIAutomationElement> element;
            if(FAILED(entries->GetElement(i,&element))||!element)continue;
            auto name=elementString(*element.Get(),&IUIAutomationElement::get_CachedName);
            if(name.empty())continue;
            auto id=runtimeId(*element.Get());
            if(id.empty())continue;
            auto help=elementString(*element.Get(),&IUIAutomationElement::get_CachedHelpText);
            BOOL enabled{},offscreen=TRUE;
            element->get_CachedIsEnabled(&enabled);
            element->get_CachedIsOffscreen(&offscreen);
            VARIANT pattern{};
            element->GetCachedPropertyValue(UIA_IsInvokePatternAvailablePropertyId,&pattern);
            const bool visible=!offscreen&&IsWindowVisible(root.hwnd);
            const bool invokable=enabled&&visible&&pattern.vt==VT_BOOL&&pattern.boolVal!=VARIANT_FALSE;
            VariantClear(&pattern);
            if(visible)if(const auto box=imageBounds(*element.Get()))
                candidates.push_back({element,*box,result.items.size()});
            result.items.push_back({std::move(name),std::move(help),invokable,std::move(id),{},root.hwnd});
        }
        if(candidates.empty()||!IsWindowVisible(root.hwnd))return;
        // If Explorer rearranges during capture, leave uncertain rows with their text labels.
        const WindowImage view(root.hwnd);
        for(const auto& candidate:candidates){
            auto& item=result.items[candidate.item];
            auto& live=*candidate.element.Get();
            const auto box=imageBounds(live);
            if(IsWindowVisible(root.hwnd)&&box&&EqualRect(&candidate.bounds,&*box)&&
                item.id==runtimeId(live)&&item.name==elementString(live,&IUIAutomationElement::get_CurrentName)){
                item.icon=view.crop(candidate.bounds);
            }
        }
    }
    ComPtr<IUIAutomation> automation_;
    ComPtr<IUIAutomationCondition> trayCondition_,imageCondition_;
    ComPtr<IUIAutomationCacheRequest> properties_,eventCache_;
    ComPtr<AutomationEvents> events_;
    AutomationRoot primary_,overflow_;
    DWORD explorer_{};
    HWINEVENTHOOK hook_{};
};

void reportUnavailable(TrayWorkerState& state){
    std::lock_guard lock(state.mutex);
    state.workerFailed=true;
    state.snapshot=std::make_shared<TraySnapshot>();
    state.post();
}

void workerLoop(const std::shared_ptr<TrayWorkerState>& state){
    std::unique_ptr<TrayReader> reader;
    ULONGLONG nextScan{},refreshAt{};
    while(true){
        bool active{},scan{};
        std::deque<TrayItem> actions;
        DWORD timeout=INFINITE;
        unsigned long long generation{};
        {
            std::lock_guard lock(state->mutex);
            if(state->quit)return;
            active=state->owner!=nullptr;
            generation=state->generation;
            if(active){
                actions.swap(state->actions);
                const auto now=ticks();
                if((state->scan&&now>=nextScan)||(refreshAt&&now>=refreshAt)){
                    scan=true;
                    state->scan=false;
                }else{
                    if(state->scan)timeout=static_cast<DWORD>(nextScan-now);
                    if(refreshAt)timeout=std::min(timeout,static_cast<DWORD>(refreshAt-now));
                }
            }
        }
        if(!active){
            reader.reset();
            nextScan=refreshAt=0;
        }else if(!reader){
            reader=std::make_unique<TrayReader>(state);
        }
        for(const auto& action:actions){
            {
                std::lock_guard lock(state->mutex);
                if(!state->owner||state->generation!=generation)break;
            }
            if(!reader->invoke(action,*state,generation)){
                std::lock_guard lock(state->mutex);
                if(state->generation==generation)state->post(1);
            }
        }
        if(scan){
            auto updated=std::make_shared<TraySnapshot>(reader->scan());
            const auto now=ticks();
            const auto interval=reader->refreshInterval();
            nextScan=now+scanSpacing;
            refreshAt=interval?now+interval:0;
            std::lock_guard lock(state->mutex);
            if(state->owner&&state->generation==generation&&
                (!state->snapshot||!sameSnapshot(*state->snapshot,*updated))){
                state->snapshot=std::move(updated);
                state->post();
            }
            continue;
        }
        const DWORD wait=MsgWaitForMultipleObjectsEx(1,&state->wake,timeout,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(wait==WAIT_FAILED){reportUnavailable(*state);return;}
        if(wait==WAIT_OBJECT_0+1){
            MSG message{};
            while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE)){
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
    }
}
}

TrayApps::~TrayApps(){
    if(!state_)return;
    std::lock_guard lock(state_->mutex);
    state_->owner=nullptr;
    state_->quit=true;
    SetEvent(state_->wake);
}
void TrayApps::start(HWND owner,UINT changed){
    if(!owner||!changed)return;
    if(state_){
        std::lock_guard lock(state_->mutex);
        if(state_->owner)return;
        state_->owner=owner;
        state_->changed=changed;
        ++state_->generation;
        state_->scan=true;
        if(state_->workerFailed)state_->post();
        else SetEvent(state_->wake);
        return;
    }
    auto state=std::make_shared<TrayWorkerState>(owner,changed);
    if(!state->wake)reportUnavailable(*state);
    else try{
        std::thread([state]{
            if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))){reportUnavailable(*state);return;}
            const auto dpi=SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            eventWorker=state.get();
            try{workerLoop(state);}
            catch(...){reportUnavailable(*state);}
            eventWorker=nullptr;
            if(dpi)SetThreadDpiAwarenessContext(dpi);
            CoUninitialize();
        }).detach();
    }catch(const std::system_error&){reportUnavailable(*state);}
    state_=std::move(state);
}
void TrayApps::stop(){
    if(!state_)return;
    std::lock_guard lock(state_->mutex);
    state_->owner=nullptr;
    ++state_->generation;
    if(!state_->workerFailed)state_->snapshot.reset();
    state_->actions.clear();
    SetEvent(state_->wake);
}
void TrayApps::refresh(){if(state_)state_->refresh();}
void TrayApps::invoke(const TrayItem& item){
    if(!state_)return;
    std::lock_guard lock(state_->mutex);
    if(!state_->owner||state_->workerFailed){state_->post(1);return;}
    if(state_->actions.size()<4){
        state_->actions.push_back(item);
        SetEvent(state_->wake);
    }
}
std::shared_ptr<const TraySnapshot> TrayApps::snapshot() const{
    if(!state_)return {};
    std::lock_guard lock(state_->mutex);
    return state_->owner?state_->snapshot:nullptr;
}
}
