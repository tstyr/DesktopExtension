#include "common.h"
#include "desktop.h"
#include "recovery.h"
#include "services.h"
#include "weather.h"
#include "widget.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <imm.h>
#include <shlwapi.h>
#include <gdiplus.h>
#include <wtsapi32.h>
#include <winrt/base.h>
#include <memory>
#include <numeric>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace dx {
namespace {
constexpr wchar_t dockClass[] = L"DesktopExtension.Dock";
constexpr wchar_t reserveClass[] = L"DesktopExtension.Reserve";
constexpr wchar_t previewClass[] = L"DesktopExtension.Preview";
constexpr UINT appbarMessage = WM_APP + 20, appsReady = WM_APP + 21, restoreMessage = WM_APP + 22;
constexpr UINT_PTR animationTimer=1, tickTimer=2, refreshTimer=3, edgeTimer=4, saveTimer=5, frameTimer=6, searchTimer=7, exerciseTimer=8;
constexpr int detail=100, nav=200, setting=300, dockId=1000;
constexpr GUID screenPower{0x6fe69556,0x704a,0x47a0,{0x8f,0x24,0xc2,0x8d,0x93,0x6f,0xda,0x47}};
enum class Panel { closed, media, notice, control, monitor, wallpaper, weather, fresh };
enum class Tool { settings, search, apps };
const std::array<const wchar_t*,14> pages{L"一般", L"外観", L"トップバー", L"Dock", L"壁紙", L"ウィジェット", L"メディア",L"通知",L"天気",L"監視",L"ショートカット",L"パフォーマンス",L"互換性・復旧",L"情報"};
const std::array<const wchar_t*,9> modules{L"検索",L"タスクビュー",L"メディア",L"CPU / RAM",L"時計",L"通知",L"操作",L"壁紙",L"天気"};
struct Palette { COLORREF base,card,sidebar,text,quiet,line,accent,hover; };
constexpr Palette dark{RGB(21,25,36),RGB(36,44,62),RGB(29,35,50),RGB(245,247,255),RGB(174,190,214),RGB(75,91,122),RGB(168,196,255),RGB(53,67,97)};
constexpr Palette light{RGB(237,241,252),RGB(251,252,255),RGB(227,233,247),RGB(24,34,55),RGB(67,82,109),RGB(171,187,219),RGB(47,81,162),RGB(204,219,252)};
void fill(HDC dc, RECT rect, COLORREF color) {
    auto brush=CreateSolidBrush(color);
    FillRect(dc,&rect,brush);
    DeleteObject(brush);
}
void drawText(HDC dc, std::wstring_view value, RECT rect, HFONT font, COLORREF color, UINT flags) {
    auto old=SelectObject(dc,font);
    SetBkMode(dc,TRANSPARENT); SetTextColor(dc,color);
    DrawTextW(dc,value.data(),static_cast<int>(value.size()),&rect,flags|DT_NOPREFIX);
    SelectObject(dc,old);
}
void rounded(HDC dc,RECT r,int radius,COLORREF c,bool outline=false) {
    auto brush=CreateSolidBrush(c);
    auto pen=CreatePen(PS_SOLID,1,c);
    auto oldBrush=SelectObject(dc,outline ? GetStockObject(NULL_BRUSH) : brush);
    auto oldPen=SelectObject(dc,outline ? pen : GetStockObject(NULL_PEN));
    RoundRect(dc,r.left,r.top,r.right,r.bottom,radius*2,radius*2);
    SelectObject(dc,oldBrush); SelectObject(dc,oldPen);
    DeleteObject(brush); DeleteObject(pen);
}
void crop(HWND window,int w,int h,int radius) {
    auto region=CreateRoundRectRgn(0,0,w+1,h+1,radius*2,radius*2);
    if (!SetWindowRgn(window,region,TRUE)) DeleteObject(region);
}
bool blur(HWND window,bool enabled,bool day) {
    struct Policy { int mode, flags; DWORD tint; int animation; };
    struct Attribute { int key; void* value; SIZE_T size; };
    using Function=BOOL(WINAPI*)(HWND,Attribute*);
    auto set=reinterpret_cast<Function>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetWindowCompositionAttribute"));
    if (!set) return false;
    Policy policy{enabled?3:0,0,day?0xA0F9F4EDu:0xB02B2117u,0};
    Attribute attribute{19,&policy,sizeof(policy)};
    return set(window,&attribute)!=FALSE;
}
std::wstring clockText() {
    wchar_t time[64]{};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT,0,nullptr,L"HH':'mm",time,64);
    return time;
}
std::wstring pct(int value) { return value<0?L"—":std::to_wstring(value)+L"%"; }
std::wstring filename(const std::wstring& value) { return fs::path(value).filename().wstring(); }
std::wstring selectFile(HWND owner,const wchar_t* filter,bool save=false) {
    std::wstring value(32768,L'\0');
    OPENFILENAMEW of{sizeof(of)};
    of.hwndOwner=owner; of.lpstrFile=value.data(); of.nMaxFile=static_cast<DWORD>(value.size());
    of.lpstrFilter=filter; of.lpstrDefExt=save?L"json":nullptr;
    of.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if (!(save?GetSaveFileNameW(&of):GetOpenFileNameW(&of))) return {};
    value.resize(wcslen(value.c_str()));
    return value;
}
bool isVideo(const std::wstring& path) {
    auto ext=fs::path(path).extension().wstring();
    constexpr std::wstring_view options[]{L".mp4",L".m4v",L".mov",L".webm",L".wmv",L".mkv",L".avi"};
    return std::any_of(std::begin(options),std::end(options),[&](auto option){return equal(ext,option);});
}
void activate(HWND window) {
    if (!IsWindow(window)) return;
    if (IsIconic(window)) ShowWindowAsync(window,SW_RESTORE);
    SetForegroundWindow(window);
}
struct Index { std::mutex mutex; HWND owner{}; std::vector<AppItem> apps; bool ready{}; };
struct DockItem { std::wstring exe,title; std::vector<HWND> windows; };
struct BarItem { HWND button{}; int pos{},size{}; };
struct Motion { int x{},y{},wx{},wy{},h{},w{},duration{}; ULONGLONG start{}; };
class App {
public:
    Config cfg;
    bool safe{},noTaskbar{},exercise{},showSettings{},inspection{},softMaterial{},notificationProbe{};
    std::wstring testVideo,gameRule,testCity;
    int run();
    static LRESULT CALLBACK callback(HWND window,UINT msg,WPARAM w,LPARAM l);
private:
    HWND bar{},dock{},reservedWindow{},tool{},preview{},list{},find{},toolList{},slider{},gameEdit{},ruleEdit{},cityEdit{};
    HPOWERNOTIFY displayNotice{};
    HTHUMBNAIL thumbnail{};
    HMONITOR monitor{};
    MONITORINFO screen{sizeof(screen)};
    RECT dockRect{},reservedRect{};
    HFONT font{},bold{},heading{},smallFont{};
    HBRUSH baseBrush{},cardBrush{};
    HIMAGELIST appIcons{};
    unsigned dpi{96},taskbarCreated{};
    Recovery recovery;
    WindowTracker tracker;
    Metrics metrics;
    std::unique_ptr<Services> services;
    std::unique_ptr<Wallpaper> wallpaper;
    std::unique_ptr<Weather> weather;
    WidgetHost widgets;
    Forecast forecast;
    std::shared_ptr<Index> index;
    ServiceSnapshot snapshot;
    Panel panel{Panel::closed};
    Tool toolType{Tool::settings};
    std::array<BarItem,9> barItems;
    std::vector<HWND> panelChildren,toolChildren,dockChildren;
    std::vector<DockItem> dockItems;
    std::vector<AppItem> results;
    std::vector<unsigned> noticeIds;
    std::unordered_map<std::wstring,HICON> icons;
    Motion motion;
    Notice newest;
    std::wstring status,video,explorer,clock,previewTitle;
    int page{},hover{-1},scenarioStep{};
    ULONGLONG started{ticks()},edgeSince{},insideAt{},dismissAfter{},noticeUntil{};
    bool registered{},shellHidden{},temporaryTray{},guard{},barGlass{},dockGlass{},opaque{},full{},locked{},screenOff{},sleeping{};
    bool dirtyConfig{},dockShown{},dockOverlap{},dockForced{},dockMenuOpen{},history{},exiting{},searchIndexStarted{};
    int p(int amount) const { return dip(amount,dpi); }
    const Palette& palette() const { return cfg.light?light:dark; }
    HWND window(const wchar_t* cls,const wchar_t* title,DWORD style,DWORD ex,int w=0,int h=0);
    HWND child(HWND parent,const wchar_t* cls,const wchar_t* value,int id,int x,int y,int w,int h,DWORD style);
    HWND button(HWND parent,const wchar_t* text,int id,int x,int y,int w,int h=33);
    void init();
    void shutdown();
    void display();
    void material();
    void reserve();
    void unreserve();
    void taskbar(bool hide);
    void reconnect();
    void measureBar();
    void layoutBar();
    void animate();
    void setPanel(Panel next);
    void panelWidgets();
    void mainCommand(int id);
    void panelCommand(int id,int event);
    void drawBar(HDC dc,RECT rect);
    void drawDock(HDC dc,RECT rect);
    void drawButton(const DRAWITEMSTRUCT& item,HWND parent);
    void drawArtwork(HDC dc,RECT r);
    void showTool(Tool type);
    void buildTool();
    void buildSettings();
    void settingsCommand(int id,int event);
    void drawTool(HDC dc,RECT rect);
    void fillResults();
    void openResult();
    void indexApps();
    void refreshWindows();
    void layoutDock();
    void refreshDockVisibility();
    void selectDock(int at);
    void contextDock(int at);
    void dockPreview(int at);
    void closePreview();
    HICON icon(const std::wstring& path);
    void startVideo(const std::wstring& path);
    void applyWallpaper(const std::wstring& path);
    void policy();
    void serviceChanged(WPARAM value);
    void updateWidgets();
    void timer(UINT_PTR id);
    LRESULT handle(HWND window,UINT msg,WPARAM w,LPARAM l);
};
HWND App::window(const wchar_t* cls,const wchar_t* title,DWORD style,DWORD ex,int w,int h) {
    return CreateWindowExW(ex,cls,title,style,CW_USEDEFAULT,CW_USEDEFAULT,w,h,nullptr,nullptr,instance(),this);
}
HWND App::child(HWND parent,const wchar_t* cls,const wchar_t* value,int id,int x,int y,int w,int h,DWORD style) {
    auto control=CreateWindowExW(0,cls,value,WS_CHILD|WS_VISIBLE|style,p(x),p(y),p(w),p(h),parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance(),nullptr);
    if (control) SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    return control;
}
HWND App::button(HWND parent,const wchar_t* text,int id,int x,int y,int w,int h) {
    return child(parent,L"BUTTON",text,id,x,y,w,h,BS_OWNERDRAW|WS_TABSTOP);
}
HICON App::icon(const std::wstring& path) {
    if (auto found=icons.find(path);found!=icons.end()) return found->second;
    if (icons.size()>=160 || path.empty()) return nullptr;
    return icons.emplace(path,targetIcon(path)).first->second;
}
void App::material() {
    DWORD transparency=1,size=sizeof(transparency);
    HIGHCONTRASTW high{sizeof(high)};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(high),&high,0);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"EnableTransparency",RRF_RT_REG_DWORD,nullptr,&transparency,&size);
    opaque=!transparency || (high.dwFlags&HCF_HIGHCONTRASTON);
    auto set=[&](HWND surface) {
        if (!surface) return false;
        const auto styles=GetWindowLongPtrW(surface,GWL_EXSTYLE)&~static_cast<LONG_PTR>(WS_EX_LAYERED);
        SetWindowLongPtrW(surface,GWL_EXSTYLE,styles);
        DWM_WINDOW_CORNER_PREFERENCE corners=DWMWCP_DONOTROUND;
        DwmSetWindowAttribute(surface,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof(corners));
        DWM_SYSTEMBACKDROP_TYPE backdrop=DWMSBT_TRANSIENTWINDOW;
        if (surface==bar&&cfg.glass&&!opaque) {
            auto hr=DwmSetWindowAttribute(surface,DWMWA_SYSTEMBACKDROP_TYPE,&backdrop,sizeof(backdrop));
            log(L"DWM public backdrop probe "+errorHex(hr));
        }
        backdrop=DWMSBT_NONE;
        DwmSetWindowAttribute(surface,DWMWA_SYSTEMBACKDROP_TYPE,&backdrop,sizeof(backdrop));
        blur(surface,false,cfg.light);
        bool enabled=cfg.glass&&!opaque&&blur(surface,true,cfg.light);
        MARGINS margins{enabled?-1:0,0,0,0};
        DwmExtendFrameIntoClientArea(surface,&margins);
        if (!enabled&&!opaque) {
            SetWindowLongPtrW(surface,GWL_EXSTYLE,styles|WS_EX_LAYERED);
            SetLayeredWindowAttributes(surface,0,246,LWA_ALPHA);
        }
        SetWindowPos(surface,nullptr,0,0,0,0,SWP_NOZORDER|SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        RedrawWindow(surface,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        return enabled;
    };
    barGlass=set(bar); dockGlass=set(dock);
    log(barGlass?L"Glass accent blur enabled":L"Compatibility fill enabled");
    if (baseBrush) DeleteObject(baseBrush);
    if (cardBrush) DeleteObject(cardBrush);
    baseBrush=CreateSolidBrush(palette().base); cardBrush=CreateSolidBrush(palette().card);
    if (tool) RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_ERASE);
}
void App::display() {
    auto old=screen.rcMonitor;
    monitor=MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    GetMonitorInfoW(monitor,&screen);
    auto found=GetDpiForWindow(bar); dpi=found?found:96;
    auto make=[&](int size,int weight) {return CreateFontW(-p(size),0,0,0,weight,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");};
    auto oldFonts=std::array{font,bold,smallFont,heading};
    font=make(14,FW_NORMAL); bold=make(14,FW_SEMIBOLD); smallFont=make(12,FW_NORMAL); heading=make(29,FW_SEMIBOLD);
    for (auto& item:barItems) if(item.button) SendMessageW(item.button,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    for (HWND ctrl:dockChildren) SendMessageW(ctrl,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    if (tool) buildTool();
    if (!panelChildren.empty()) panelWidgets();
    for (auto handle:oldFonts) if(handle) DeleteObject(handle);
    MONITORINFOEXW mi{}; mi.cbSize=sizeof(mi); GetMonitorInfoW(monitor,&mi);
    DEVMODEW mode{}; mode.dmSize=sizeof(mode); EnumDisplaySettingsW(mi.szDevice,ENUM_CURRENT_SETTINGS,&mode);
    log(L"Display "+std::to_wstring(width(screen.rcMonitor))+L"x"+std::to_wstring(height(screen.rcMonitor))+
        L" dpi="+std::to_wstring(dpi)+L" refresh="+std::to_wstring(mode.dmDisplayFrequency));
    reserve();
    measureBar(); layoutDock();
    if (wallpaper&&wallpaper->active()&&!EqualRect(&old,&screen.rcMonitor)&&!wallpaper->reconnect(screen.rcMonitor))
        startVideo(video);
}
void App::reserve() {
    if (!reservedWindow||!cfg.reserveTop||safe) { unreserve(); return; }
    APPBARDATA data{sizeof(data),reservedWindow,appbarMessage,ABE_TOP};
    if (!registered) registered=SHAppBarMessage(ABM_NEW,&data)!=0;
    if (!registered) return;
    data.rc=screen.rcMonitor; data.rc.bottom=data.rc.top+p(54);
    SHAppBarMessage(ABM_QUERYPOS,&data);
    data.rc.bottom=data.rc.top+p(54);
    if (EqualRect(&data.rc,&reservedRect)) return;
    SHAppBarMessage(ABM_SETPOS,&data); reservedRect=data.rc;
    SetWindowPos(reservedWindow,HWND_BOTTOM,data.rc.left,data.rc.top,width(data.rc),height(data.rc),SWP_NOACTIVATE);
}
void App::unreserve() {
    if (!registered) return;
    APPBARDATA data{sizeof(data),reservedWindow};
    SHAppBarMessage(ABM_REMOVE,&data); registered=false; reservedRect={};
}
void App::taskbar(bool hide) {
    if (!hide) {
        restoreTaskbar(); shellHidden=false; temporaryTray=true; layoutDock(); return;
    }
    if (safe||noTaskbar||shellHidden) return;
    if (!guard) guard=recovery.start();
    if (!guard) { log(L"Guard unavailable; taskbar unchanged"); return; }
    temporaryTray=false;
    shellHidden=recovery.hideTaskbar();
    if (!shellHidden) restoreTaskbar();
    layoutDock();
}
void App::reconnect() {
    auto current=shellFingerprint();
    if (current.empty()||current==explorer) return;
    explorer=current;
    log(L"Explorer handles changed");
    restoreTaskbar(); shellHidden=false;
    registered=false; reservedRect={}; reserve();
    if (cfg.hideTaskbar&&!temporaryTray) taskbar(true);
    if (wallpaper&&!video.empty()&&(!wallpaper->active()||!wallpaper->reconnect(screen.rcMonitor))) {
        auto path=video; startVideo(path);
    }
}
void App::measureBar() {
    const auto previous=barItems;
    const auto& media=snapshot.media;
    clock=clockText();
    const std::array<std::wstring,9> captions{L"検索",L"タスクビュー",media.title.empty()?L"メディア":media.title,
        L"CPU "+pct(metrics.cpu)+L"   RAM "+pct(metrics.ram),clock,
        snapshot.notices.empty()?L"通知":L"通知 "+std::to_wstring(snapshot.notices.size()),L"操作",L"壁紙",forecast.current.empty()?L"天気":forecast.current};
    const std::array<int,9> spans{52,90,media.title.empty()?79:171,163,65,60,55,58,103};
    const int maximum=std::max(p(160),std::min(p(960),width(screen.rcMonitor)-p(32)));
    int total=p(20);
    for (size_t i=0;i<barItems.size();++i) {
        auto& item=barItems[i]; item.size=0;
        if (item.button&&windowText(item.button)!=captions[i]) SetWindowTextW(item.button,captions[i].c_str());
    }
    auto add=[&](int id) {
        auto& item=barItems[id-1];
        if (item.size||total+p(spans[id-1])>maximum) return;
        item.pos=total-p(10); item.size=p(spans[id-1]); total+=item.size;
    };
    if (panel!=Panel::fresh) {
        int expected=std::accumulate(cfg.modules.begin(),cfg.modules.end(),p(20),[&](int n,int id){return n+p(spans[id-1]);});
        if (expected>maximum) {add(5);add(7);}
        for (int id:cfg.modules) {
            if ((id==3&&!cfg.showMedia)||(id==4&&!cfg.showMetrics)||(id==6&&!cfg.showNotifications)||(id==9&&!cfg.weatherBar)) continue;
            add(id);
        }
        add(5);add(7);
    }
    const int content=total;
    int h=p(40);
    switch (panel) {
    case Panel::media: h=p(243); total=std::max(total,p(430)); break;
    case Panel::notice: h=p(350); total=std::max(total,p(430)); break;
    case Panel::control: h=p(239); total=std::max(total,p(385)); break;
    case Panel::monitor: h=p(246); total=std::max(total,p(385)); break;
    case Panel::wallpaper: h=p(304); total=std::max(total,p(425)); break;
    case Panel::weather: h=p(395); total=std::max(total,p(482)); break;
    case Panel::fresh: h=p(126); total=p(416); break;
    default: break;
    }
    total=std::min(total,maximum);
    for (auto& item:barItems) if (item.size) item.pos+=(total-content)/2;
    if (motion.wx==total&&motion.wy==h&&motion.w) {
        const bool moved=!std::equal(previous.begin(),previous.end(),barItems.begin(),[](auto& a,auto& b){
            return a.pos==b.pos&&a.size==b.size;
        });
        if(moved)layoutBar();
        return;
    }
    BOOL systemAnimation=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&systemAnimation,0);
    motion={motion.w,motion.h,total,h,motion.h,motion.w,h>motion.h?220:180,ticks()};
    if (!motion.w||!systemAnimation||cfg.reduceMotion) {
        motion.w=total; motion.h=h; layoutBar();
    } else SetTimer(bar,animationTimer,10,nullptr);
}
void App::layoutBar() {
    if (!motion.w) return;
    auto w=motion.w,h=motion.h;
    SetWindowPos(bar,HWND_TOPMOST,screen.rcMonitor.left+(width(screen.rcMonitor)-w)/2,screen.rcMonitor.top+p(10),
        w,h,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    crop(bar,w,h,p(h<=p(40)?20:22));
    for (auto& item:barItems) if (item.button) {
        int x=item.pos+(w-motion.wx)/2;
        bool visible=item.size&&x>=p(3)&&x+item.size<=w-p(3);
        SetWindowPos(item.button,nullptr,x,p(3),item.size,p(34),SWP_NOACTIVATE|SWP_NOZORDER|(visible?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    }
    for (auto ctrl:panelChildren) ShowWindow(ctrl,h>=motion.wy-p(13)?SW_SHOWNA:SW_HIDE);
    InvalidateRect(bar,nullptr,FALSE);
}
void App::animate() {
    auto age=ticks()-motion.start;
    const double t=std::min(1.0,static_cast<double>(age)/motion.duration);
    const auto easing=1-(1-t)*(1-t)*(1-t);
    motion.w=static_cast<int>(std::lround(motion.x+(motion.wx-motion.x)*easing));
    motion.h=static_cast<int>(std::lround(motion.y+(motion.wy-motion.y)*easing));
    layoutBar();
    if (t>=1) {
        KillTimer(bar,animationTimer);
        log(L"Capsule settled "+std::to_wstring(motion.w)+L"x"+std::to_wstring(motion.h)+L" in "+std::to_wstring(age)+L" ms");
    }
}
void App::setPanel(Panel next) {
    if (next==panel) next=Panel::closed;
    if (next==panel) return;
    panel=next;
    panelWidgets(); measureBar();
    dismissAfter=ticks()+350;
    if (panel!=Panel::closed&&panel!=Panel::fresh) SetForegroundWindow(bar);
}
void App::mainCommand(int id) {
    switch(id) {
    case 1: showTool(Tool::search); break;
    case 2: launchTarget(L"shell:::{3080F90E-D7AD-11D9-BD98-0000947B0257}"); break;
    case 3: setPanel(Panel::media); break;
    case 4: case 5: setPanel(Panel::monitor); break;
    case 6: setPanel(Panel::notice); break;
    case 7: setPanel(Panel::control); break;
    case 8: setPanel(Panel::wallpaper); break;
    case 9: setPanel(Panel::weather); break;
    }
}
void App::panelWidgets() {
    for (auto ctrl:panelChildren) DestroyWindow(ctrl);
    panelChildren.clear(); list=nullptr;slider=nullptr;
    auto add=[&](const wchar_t* text,int id,int x,int y,int w) {
        auto h=button(bar,text,detail+id,x,y,w);
        panelChildren.push_back(h); return h;
    };
    auto selection=[&](int id,int x,int y,int w,int h) {
        list=child(bar,L"LISTBOX",L"",detail+id,x,y,w,h,WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT);
        panelChildren.push_back(list);
    };
    auto range=[&](int id,const wchar_t* label,int x,int y,int w,int max,int value) {
        auto h=child(bar,TRACKBAR_CLASSW,label,detail+id,x,y,w,27,WS_TABSTOP|TBS_NOTICKS);
        SendMessageW(h,TBM_SETRANGE,TRUE,MAKELPARAM(0,max)); SendMessageW(h,TBM_SETPOS,TRUE,value);
        panelChildren.push_back(h); return h;
    };
    if (panel==Panel::media) {
        EnableWindow(add(L"前へ",1,18,161,85),snapshot.media.previous);
        EnableWindow(add(snapshot.media.playing?L"一時停止":L"再生",2,110,161,97),snapshot.media.toggle);
        EnableWindow(add(L"次へ",3,214,161,85),snapshot.media.next);
        if (snapshot.media.seek&&snapshot.media.length>0) {
            const auto progress=std::clamp(snapshot.media.position*1000/snapshot.media.length,0LL,1000LL);
            range(30,L"再生位置",18,203,300,1000,static_cast<int>(progress));
        }
    }
    if (panel==Panel::notice) {
        if (!snapshot.notificationEnabled||snapshot.access!=1) {
            add(snapshot.notificationEnabled?L"再接続":L"通知連携を有効にする",4,18,157,224);
            add(L"通知設定",5,18,198,112); add(L"プライバシー設定",18,139,198,152);
        } else {
            selection(40,18,104,350,106);
            noticeIds.clear();
            std::vector<Notice> notices=history?std::vector<Notice>(snapshot.recent.begin(),snapshot.recent.end()):snapshot.notices;
            std::stable_sort(notices.begin(),notices.end(),[](auto& a,auto& b){return a.app<b.app;});
            std::wstring previous;
            for (auto& entry:notices) {
                std::wstring item=(entry.app==previous?L"   ":entry.app+L"  ·  ")+entry.title;
                SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(item.c_str()));
                noticeIds.push_back(entry.id); previous=entry.app;
            }
            if (!noticeIds.empty()) SendMessageW(list,LB_SETCURSEL,0,0);
            add(history?L"現在の通知":L"取得履歴",6,18,302,105);
            EnableWindow(add(L"選択した通知を閉じる",7,132,302,171),!history&&!notices.empty());
        }
    }
    if (panel==Panel::control) {
        float volume{}; bool mute{};
        const bool available=SUCCEEDED(defaultVolume(volume,mute));
        slider=range(31,L"システム音量",18,109,231,100,static_cast<int>(volume*100));
        EnableWindow(slider,available);
        EnableWindow(add(mute?L"消音解除":L"ミュート",8,255,104,98),available);
        add(L"音声出力",9,18,147,106); add(L"Wi-Fi",10,132,147,92); add(L"Bluetooth",11,232,147,120);
        add(L"ディスプレイ",12,18,190,128); add(L"設定",13,154,190,90);
    }
    if (panel==Panel::weather) {
        add(L"Open-Meteo",21,18,346,125);
        add(L"天気の設定",20,150,346,127);
    }
    if (panel==Panel::wallpaper) {
        add(L"ファイルを選ぶ",14,18,112,131);add(L"ギャラリー",15,157,112,110);add(L"動画を終了",16,274,112,107);
        selection(41,18,154,350,120);
        for (auto& path:cfg.gallery) {
            auto name=filename(path);
            SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(name.c_str()));
        }
    }
}
void App::panelCommand(int id,int event) {
    if (id>=1&&id<=3&&services) services->transport(id==1?2:id==2?1:3);
    if (id==4&&services) {cfg.notificationAccess=true;services->requestNotifications();dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);}
    if (id==5) launchTarget(L"ms-settings:notifications");
    if (id==20) {page=8;showTool(Tool::settings);}
    if (id==21) launchTarget(L"https://open-meteo.com/");
    if (id==18) launchTarget(L"ms-settings:privacy-notifications");
    if (id==6) {history=!history;panelWidgets();layoutBar();}
    if (id==7&&list&&services) {
        const auto at=SendMessageW(list,LB_GETCURSEL,0,0);
        if (at>=0&&static_cast<size_t>(at)<noticeIds.size()) services->removeNotification(noticeIds[at]);
    }
    if (id==8) {
        float volume{}; bool mute{};
        if (SUCCEEDED(defaultVolume(volume,mute))) {bool requested=!mute;defaultVolume(volume,mute,nullptr,&requested);}
        panelWidgets();layoutBar();
    }
    if (id==9) {
        auto devices=outputDevices()+L"\r\nWindows のサウンド設定を開きますか？";
        if (MessageBoxW(bar,devices.c_str(),L"音声出力",MB_YESNO|MB_ICONINFORMATION)==IDYES) launchTarget(L"ms-settings:sound");
    }
    if (id==10) launchTarget(L"ms-settings:network-wifi");
    if (id==11) launchTarget(L"ms-settings:bluetooth");
    if (id==12) launchTarget(L"ms-settings:display");
    if (id==13) showTool(Tool::settings);
    if (id==15) {page=4;showTool(Tool::settings);}
    if (id==16) {cfg.video.clear();startVideo({});dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);}
    if (id==14) applyWallpaper(selectFile(bar,L"壁紙\0*.jpg;*.jpeg;*.png;*.bmp;*.mp4;*.webm;*.mkv;*.mov;*.wmv;*.m4v;*.avi\0すべて\0*.*\0"));
    if (id==40) InvalidateRect(bar,nullptr,FALSE);
    if (id==41&&event==LBN_DBLCLK) {
        auto at=SendMessageW(list,LB_GETCURSEL,0,0);
        if (at>=0&&static_cast<size_t>(at)<cfg.gallery.size()) applyWallpaper(std::wstring(cfg.gallery[at]));
    }
}
void App::startVideo(const std::wstring& path) {
    if (!wallpaper) return;
    video=path;
    KillTimer(bar,frameTimer);
    if (path.empty()) {wallpaper->close();status=L"静止画を表示中";}
    else if (wallpaper->open(path,screen.rcMonitor)) status=L"動画を準備中";
    else status=wallpaper->status();
    InvalidateRect(bar,nullptr,FALSE);
}
void App::applyWallpaper(const std::wstring& path) {
    if (path.empty()) return;
    if (isVideo(path)) { cfg.video=path;startVideo(path); }
    else {
        HRESULT hr=Wallpaper::staticImage(path,monitor);
        if (FAILED(hr)) { status=L"壁紙を適用できません "+errorHex(hr);InvalidateRect(bar,nullptr,FALSE);return;}
        cfg.image=path;cfg.video.clear();startVideo({});
    }
    std::erase(cfg.gallery,path);cfg.gallery.insert(cfg.gallery.begin(),path);
    if (cfg.gallery.size()>80) cfg.gallery.pop_back();
    dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);
    if (panel==Panel::wallpaper) {panelWidgets();layoutBar();}
    if (tool&&toolType==Tool::settings&&page==4) buildTool();
}
void App::policy() {
    auto active=GetForegroundWindow();
    const bool foregroundFull=tracker.fullscreen(active);
    const bool suppress=foregroundFull||locked||screenOff||sleeping;
    if (full!=suppress) {
        full=suppress;
        ShowWindow(bar,full?SW_HIDE:SW_SHOWNOACTIVATE);
        if (full) {closePreview();if(panel==Panel::fresh)setPanel(Panel::closed);}
        refreshDockVisibility();
    }
    if (!wallpaper||!wallpaper->loaded()) return;
    const bool game=foregroundFull&&knownGame(active,gameRule.empty()?cfg.game:gameRule,cfg.keepPlaying);
    const bool covered=foregroundFull||(IsZoomed(active)&&MonitorFromWindow(active,MONITOR_DEFAULTTONULL)==monitor);
    const bool pause=locked||screenOff||sleeping||game||(cfg.saver&&covered);
    const bool wasPaused=wallpaper->paused();
    wallpaper->updatePolicy(pause,ticks());
    if (wallpaper->paused()) KillTimer(bar,frameTimer);
    else if (wasPaused) SetTimer(bar,frameTimer,15,nullptr);
}
void App::drawArtwork(HDC dc,RECT r) {
    if (snapshot.media.artwork.empty()) return;
    ComPtr<IStream> stream;
    stream.Attach(SHCreateMemStream(snapshot.media.artwork.data(),static_cast<UINT>(snapshot.media.artwork.size())));
    if (!stream) return;
    Gdiplus::Bitmap bitmap(stream.Get());
    if (bitmap.GetLastStatus()!=Gdiplus::Ok) return;
    Gdiplus::Graphics graphics(dc);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.DrawImage(&bitmap,static_cast<int>(r.left),static_cast<int>(r.top),width(r),height(r));
}
void App::drawBar(HDC dc,RECT rect) {
    auto& c=palette();
    fill(dc,rect,barGlass?RGB(0,0,0):c.base);
    rounded(dc,rect,p(height(rect)<=p(40)?20:22),c.line,true);
    if (panel==Panel::closed||height(rect)<p(61)) return;
    auto text=[&](const std::wstring& value,int y,int h,bool strong=false,int x=20) {
        drawText(dc,value,{p(x),p(y),rect.right-p(18),p(y+h)},strong?bold:font,strong?c.text:c.quiet,
            DT_WORDBREAK|DT_EDITCONTROL|DT_END_ELLIPSIS);
    };
    if (panel!=Panel::fresh) fill(dc,{p(18),p(42),rect.right-p(18),p(43)},c.line);
    if (panel==Panel::media) {
        bool artwork=!snapshot.media.artwork.empty();
        if (artwork) drawArtwork(dc,{p(20),p(59),p(109),p(148)});
        auto& media=snapshot.media;
        text(media.title.empty()?L"再生中のメディアがありません":media.title,66,42,true,artwork?124:20);
        text(media.title.empty()?L"音楽や動画を再生すると、ここに表示されます。":media.artist,114,37,false,artwork?124:20);
    }
    if (panel==Panel::control) text(L"コントロールセンター",64,28,true);
    if (panel==Panel::notice) {
        text(L"通知センター",60,27,true);
        if (!snapshot.notificationEnabled) text(L"Windows の通知をこのパソコン内で表示します。",105,46);
        else if (snapshot.access!=1) text(snapshot.access==2?L"通知アクセスが許可されていません。":L"通知アクセスを有効にすると、ここに表示されます。",104,45);
        else if (noticeIds.empty()) text(L"表示する通知はありません。",224,45);
        else if (list) {
            auto at=SendMessageW(list,LB_GETCURSEL,0,0);
            if (at>=0&&static_cast<size_t>(at)<noticeIds.size()) {
                auto findNotice=[&](const auto& set) {
                    auto position=std::find_if(set.begin(),set.end(),[&](const Notice& n){return n.id==noticeIds[at];});
                    if(position!=set.end()){text(position->title,218,30,true);text(position->body,249,43);}
                };
                if (history) findNotice(snapshot.recent); else findNotice(snapshot.notices);
            }
        }
    }
    if (panel==Panel::monitor) {
        text(L"システム監視",60,29,true);
        text(L"CPU "+pct(metrics.cpu)+L"     メモリ "+pct(metrics.ram),90,25);
        RECT graph{p(20),p(123),rect.right-p(21),p(202)};
        fill(dc,graph,c.card);
        if (metrics.history.size()>1) {
            auto pen=CreatePen(PS_SOLID,p(2),c.accent);
            auto old=SelectObject(dc,pen);
            int i=0;
            const int count=static_cast<int>(metrics.history.size())-1;
            for (int item:metrics.history) {
                auto x=graph.left+(width(graph)-1)*i/count, y=graph.bottom-1-(height(graph)-1)*item/100;
                if(i++==0) MoveToEx(dc,x,y,nullptr);else LineTo(dc,x,y);
            }
            SelectObject(dc,old);DeleteObject(pen);
        }
        text(L"CPU 使用率 · 最大 90 秒",212,25);
    }
    if (panel==Panel::wallpaper) {text(L"壁紙",55,23,true);text(status.empty()?L"ローカルの静止画・動画を選択":status,81,24);}
    if (panel==Panel::weather) {
        text(forecast.place.empty()?L"天気":forecast.place,60,26,true);
        text(forecast.current.empty()?(forecast.busy?L"取得中":L"天気を取得できません"):forecast.current,87,25,true);
        if (!forecast.updated.empty())text((forecast.stale?L"前回の取得  ":L"更新  ")+forecast.updated,111,24);
        text(L"週間予報",148,23,true);text(L"時間別",148,23,true,278);
        const auto color=c.quiet;
        drawText(dc,forecast.daily,{p(20),p(175),p(266),p(318)},smallFont,color,DT_WORDBREAK|DT_EDITCONTROL);
        drawText(dc,forecast.hourly,{p(278),p(175),rect.right-p(16),p(318)},smallFont,color,DT_WORDBREAK|DT_EDITCONTROL);
        text(L"気象データ  Open-Meteo",321,21);
    }
    if (panel==Panel::fresh) {text(newest.app,17,25,true);text(newest.title,47,29,true);text(newest.body,79,36);}
}


#include "dock_ui.inc"
#include "settings_ui.inc"
#include "lifecycle.inc"
