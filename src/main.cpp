#include "common.h"
#include "desktop.h"
#include "recovery.h"
#include "services.h"
#include "weather.h"
#include "widget.h"
#include "design.h"
#include "system_data.h"
#include "thumbnails.h"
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
constexpr std::array<std::wstring_view,12> routes{L"settings",L"search",L"apps",L"control",L"media",
    L"notifications",L"wallpaper",L"weather",L"monitor",L"mixer",L"gallery",L"dock"};
unsigned routeNumber(const std::wstring& name) {
    auto found=std::find(routes.begin(),routes.end(),name);
    return found==routes.end()?0u:static_cast<unsigned>(found-routes.begin())+1;
}
constexpr UINT slideFinished=WM_APP+23, radiosReady=WM_APP+24, filesReady=WM_APP+25, openSurface=WM_APP+27;
constexpr UINT appbarMessage = WM_APP + 20, appsReady = WM_APP + 21, restoreMessage = WM_APP + 22;
constexpr UINT_PTR animationTimer=1, tickTimer=2, refreshTimer=3, edgeTimer=4, saveTimer=5, frameTimer=6, searchTimer=7, exerciseTimer=8, toolTimer=9, dockTimer=10, mediaTimer=11, gridIconTimer=12;
constexpr int detail=100, nav=200, setting=300, dockId=1000;
constexpr GUID screenPower{0x6fe69556,0x704a,0x47a0,{0x8f,0x24,0xc2,0x8d,0x93,0x6f,0xda,0x47}};
enum class Panel { closed, media, notice, control, monitor, wallpaper, weather, fresh };
enum class Tool { settings, search, apps };
const std::array<const wchar_t*,14> pages{L"一般", L"外観", L"トップバー", L"Dock", L"壁紙", L"ウィジェット", L"メディア",L"通知",L"天気",L"監視",L"ショートカット",L"パフォーマンス",L"互換性・復旧",L"情報"};
const std::array<const wchar_t*,9> modules{L"検索",L"タスクビュー",L"メディア",L"CPU / RAM",L"時計",L"通知",L"操作",L"壁紙",L"天気"};
using ui::Glyph;
using Palette=ui::Theme;
constexpr std::array<Glyph,9> moduleGlyphs{Glyph::search,Glyph::workspaces,Glyph::music,Glyph::chart,Glyph::clock,
    Glyph::bell,Glyph::controls,Glyph::wallpaper,Glyph::cloud};
constexpr std::array<Glyph,14> pageGlyphs{Glyph::settings,Glyph::palette,Glyph::controls,Glyph::apps,Glyph::wallpaper,
    Glyph::grid,Glyph::music,Glyph::bell,Glyph::cloud,Glyph::chart,Glyph::keyboard,Glyph::brightness,Glyph::shield,Glyph::info};
enum class ControlPage {overview,output,mixer,network,radio};
struct AsyncSurface {
    std::mutex mutex;
    HWND owner{};
    RadioStatus radio;
    FileQueryResult files;
    unsigned long long generation{},fileComplete{};
    std::wstring pendingQuery;
    bool fileRunning{};
};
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
    Policy policy{enabled?4:0,0,day?0xD8F1F0EFu:0xD9232222u,0};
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
    std::wstring testVideo,gameRule,testCity,initialRoute,reviewAssets;
    int run();
    static LRESULT CALLBACK callback(HWND window,UINT msg,WPARAM w,LPARAM l);
private:
    HWND bar{},dock{},reservedWindow{},tool{},preview{},list{},find{},toolList{},slider{},gameEdit{},ruleEdit{},cityEdit{};
    HPOWERNOTIFY displayNotice{};
    HWND tips{};
    HFONT hero{},mono{};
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
    SystemTelemetry telemetry;
    ControlPage controlPage{ControlPage::overview};
    std::shared_ptr<AsyncSurface> async;
    RadioStatus radio;
    std::vector<AudioStream> audio;
    std::vector<Notice> visibleNotices;
    std::vector<AppItem> recentApps;
    std::wstring latestSearch;
    bool filePending{},fileUnavailable{},indexReady{},toolClosing{};
    ULONGLONG toolStart{},dockStart{},mediaAt{};
    RECT toolFinal{};
    double dockOffset{},dockFrom{},dockTo{};
    std::vector<double> magnification, magnifyFrom;
    ULONGLONG magnifyStart{};
    int sourceHover{-1};
    std::unique_ptr<Services> services;
    std::unique_ptr<Wallpaper> wallpaper;
    std::unique_ptr<Weather> weather;
    std::unique_ptr<Thumbnails> thumbs;
    int galleryChoice{-1};
    std::vector<HWND> galleryButtons;
    void galleryGrid();
    void refreshGalleryIcons();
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
    std::unique_ptr<Gdiplus::Bitmap> art,previousArt;
    ComPtr<IStream> artStream,previousArtStream;
    ULONGLONG artworkAt{};
    void loadArtwork();
    Motion motion;
    Notice newest;
    std::wstring status,video,explorer,clock,previewTitle;
    int page{},hover{-1},scenarioStep{},gridPage{},galleryPage{},gridImageNext{};
    int dragDock{-1};POINT dragOrigin{};bool dragActive{};
    std::vector<std::wstring> galleryDisplayed;
    void loadGridImages();
    ULONGLONG started{ticks()},edgeSince{},insideAt{},dismissAfter{},noticeUntil{},dockVisibleUntil{};
    bool registered{},shellHidden{},temporaryTray{},guard{},barGlass{},dockGlass{},opaque{},full{},locked{},screenOff{},sleeping{};
    bool dirtyConfig{},dockShown{},dockOverlap{},dockForced{},dockMenuOpen{},history{},exiting{},searchIndexStarted{};
    int p(int amount) const { return dip(amount,static_cast<UINT>(MulDiv(dpi,cfg.uiScale,100))); }
    Palette palette() const {
        Palette color=cfg.light?ui::day:ui::night;
        const std::array<COLORREF,4> darkTints{ui::night.accent,RGB(166,221,194),RGB(243,194,150),RGB(185,206,246)};
        const std::array<COLORREF,4> lightTints{ui::day.accent,RGB(38,110,76),RGB(143,76,32),RGB(51,91,172)};
        color.accent=(cfg.light?lightTints:darkTints)[static_cast<size_t>(cfg.tint)];
        color.focus=ui::mix(color.accent,color.text,.1);
        return color;
    }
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
    static LRESULT CALLBACK buttonSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    static LRESULT CALLBACK sliderSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    static LRESULT CALLBACK scrollSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    void tooltip(HWND item);
    void drawList(const DRAWITEMSTRUCT& item,HWND parent);
    void requestFiles(const std::wstring& input);
    void requestRadios();
    void drawPanelContent(HDC dc,RECT area);
    void animateTool();
    void closeTool();
    void animateDock();
    void hoverDock(int at);
    void reorderDock(int from,int to);
    void audioChanged(HWND control);
    void openRoute(unsigned route);
    int listItemHeight(int id) const;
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
    auto handle=child(parent,L"BUTTON",text,id,x,y,w,h,BS_OWNERDRAW|WS_TABSTOP|BS_NOTIFY);
    if(handle) {
        SetWindowSubclass(handle,buttonSkin,1,reinterpret_cast<DWORD_PTR>(this));
        if(parent==bar||parent==dock)tooltip(handle);
    }
    return handle;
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
            SetLayeredWindowAttributes(surface,0,static_cast<BYTE>(cfg.surfaceOpacity*255/100),LWA_ALPHA);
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
        DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,cfg.face.empty()?L"Segoe UI":cfg.face.c_str());};
    auto oldFonts=std::array{font,bold,smallFont,heading,hero,mono};
    font=make(14,FW_NORMAL);bold=make(14,FW_SEMIBOLD);smallFont=make(12,FW_NORMAL);
    heading=make(20,FW_SEMIBOLD);hero=make(29,FW_SEMIBOLD);
    mono=CreateFontW(-p(13),0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,FIXED_PITCH,L"Cascadia Mono");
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
    const std::array<int,9> spans{36,36,media.title.empty()?36:181,99,86,48,36,36,108};
    const int maximum=std::max(p(160),std::min(p(960),width(screen.rcMonitor)-p(32)));
    int total=p(cfg.spacing*2);
    for (size_t i=0;i<barItems.size();++i) {
        auto& item=barItems[i]; item.size=0;
        if (item.button&&windowText(item.button)!=captions[i]) SetWindowTextW(item.button,captions[i].c_str());
    }
    auto add=[&](int id) {
        auto& item=barItems[id-1];
        if (item.size||total+p(spans[id-1])>maximum) return;
        item.pos=total-p(cfg.spacing); item.size=p(spans[id-1]); total+=item.size;
    };
    if (panel==Panel::closed) {
        int expected=std::accumulate(cfg.modules.begin(),cfg.modules.end(),p(20),[&](int n,int id){return n+p(spans[id-1]);});
        if (expected>maximum) {add(5);add(7);}
        for (int id:cfg.modules) {
            if ((id==3&&!cfg.showMedia)||(id==4&&!cfg.showMetrics)||(id==6&&!cfg.showNotifications)||(id==9&&!cfg.weatherBar)) continue;
            add(id);
        }
        add(5);add(7);
    } else if(panel!=Panel::fresh) {
        add(1);
        if(panel==Panel::media)add(3);
        if(panel==Panel::monitor)add(4);
        if(panel==Panel::notice)add(6);
        if(panel==Panel::wallpaper)add(8);
        if(panel==Panel::weather)add(9);
        add(5);
        add(7);
    }
    const int content=total;
    int h=p(40);
    switch (panel) {
    case Panel::media: h=p(264); total=std::max(total,p(446)); break;
    case Panel::notice: h=p(398); total=std::max(total,p(466)); break;
    case Panel::control: h=p(controlPage==ControlPage::overview?430:350); total=std::max(total,p(430)); break;
    case Panel::monitor: h=p(278); total=std::max(total,p(422)); break;
    case Panel::wallpaper: h=p(312); total=std::max(total,p(480)); break;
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
    motion={motion.w,motion.h,total,h,motion.h,motion.w,h>motion.h?ui::openDuration:h<motion.h?ui::closeDuration:ui::widthDuration,ticks()};
    if (!motion.w||!systemAnimation||cfg.reduceMotion) {
        motion.w=total; motion.h=h; layoutBar();
    } else SetTimer(bar,animationTimer,10,nullptr);
}
void App::layoutBar() {
    if (!motion.w) return;
    auto w=motion.w,h=motion.h;
    SetWindowPos(bar,HWND_TOPMOST,screen.rcMonitor.left+(width(screen.rcMonitor)-w)/2,screen.rcMonitor.top+p(ui::topInset),
        w,h,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    crop(bar,w,h,p(h<=p(ui::capsuleHeight)?20:cfg.corner));
    for (auto& item:barItems) if (item.button) {
        int x=item.pos+(w-motion.wx)/2;
        bool visible=item.size&&x>=p(3)&&x+item.size<=w-p(3);
        SetWindowPos(item.button,nullptr,x,p(3),item.size,p(34),SWP_NOACTIVATE|SWP_NOZORDER|(visible?SWP_SHOWWINDOW:SWP_HIDEWINDOW));
    }
    for (auto ctrl:panelChildren) ShowWindow(ctrl,h>=motion.wy-p(13)?SW_SHOWNA:SW_HIDE);
    RedrawWindow(bar,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
}
void App::animate() {
    auto age=ticks()-motion.start;
    const double t=std::min(1.0,static_cast<double>(age)/motion.duration);
    const auto easing=ui::ease(t);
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
    if(panel==Panel::control){controlPage=ControlPage::overview;requestRadios();}
    if(panel==Panel::notice&&services){services->markRead();snapshot.unread=0;}
    if(panel!=Panel::media)KillTimer(bar,mediaTimer);
    else SetTimer(bar,mediaTimer,230,nullptr);
    if(panel!=Panel::monitor)telemetry.update(false);
    panelWidgets(); measureBar();
    refreshDockVisibility();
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
    const bool monitorFull=foregroundFull&&MonitorFromWindow(active,MONITOR_DEFAULTTONULL)==monitor;
    const bool suppress=monitorFull||locked||screenOff||sleeping;
    if (full!=suppress) {
        full=suppress;
        ShowWindow(bar,full?SW_HIDE:SW_SHOWNOACTIVATE);
        if (full) {closePreview();if(panel==Panel::fresh)setPanel(Panel::closed);}
        refreshDockVisibility();
    }
    if (!wallpaper||!wallpaper->loaded()) return;
    const bool game=foregroundFull&&knownGame(active,gameRule.empty()?cfg.game:gameRule,cfg.keepPlaying);
    const bool covered=monitorFull||(IsZoomed(active)&&MonitorFromWindow(active,MONITOR_DEFAULTTONULL)==monitor);
    const bool pause=locked||screenOff||sleeping||game||(cfg.saver&&covered);
    const bool wasPaused=wallpaper->paused();
    wallpaper->updatePolicy(pause,ticks());
    if (wallpaper->paused()) KillTimer(bar,frameTimer);
    else if (wasPaused) SetTimer(bar,frameTimer,15,nullptr);
}
void App::loadArtwork() {
    previousArt=std::move(art);previousArtStream=std::move(artStream);artworkAt=ticks();
    if(snapshot.media.artwork.empty())return;
    artStream.Attach(SHCreateMemStream(snapshot.media.artwork.data(),static_cast<UINT>(snapshot.media.artwork.size())));
    if(artStream){
        auto bitmap=std::make_unique<Gdiplus::Bitmap>(artStream.Get());
        if(bitmap->GetLastStatus()==Gdiplus::Ok)art=std::move(bitmap);
    }
}
void App::drawArtwork(HDC dc,RECT r) {
    if(!art)return;
    Gdiplus::Graphics graphics(dc);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    Gdiplus::GraphicsPath mask;const auto side=static_cast<float>(std::min(width(r),height(r)));
    const auto d=std::max(2.f,side*.23f);
    const float left=static_cast<float>(r.left),top=static_cast<float>(r.top);
    mask.AddArc(left,top,d,d,180,90);mask.AddArc(r.right-d,top,d,d,270,90);
    mask.AddArc(r.right-d,r.bottom-d,d,d,0,90);mask.AddArc(left,r.bottom-d,d,d,90,90);mask.CloseFigure();
    graphics.SetClip(&mask);
    const bool fade=panel==Panel::media&&!cfg.reduceMotion&&previousArt&&ticks()-artworkAt<ui::fadeDuration;
    Gdiplus::Rect destination(r.left,r.top,width(r),height(r));
    if(fade){
        graphics.DrawImage(previousArt.get(),destination);
        const float blend=static_cast<float>(ui::ease(static_cast<double>(ticks()-artworkAt)/ui::fadeDuration));
        Gdiplus::ColorMatrix matrix{{{1,0,0,0,0},{0,1,0,0,0},{0,0,1,0,0},{0,0,0,blend,0},{0,0,0,0,1}}};
        Gdiplus::ImageAttributes opacity;opacity.SetColorMatrix(&matrix);
        graphics.DrawImage(art.get(),destination,0,0,art->GetWidth(),art->GetHeight(),Gdiplus::UnitPixel,&opacity);
    }else graphics.DrawImage(art.get(),destination);
}
#include "surface_ui.inc"
#include "panels_ui.inc"
#include "dock_ui.inc"
#include "settings_ui.inc"
#include "lifecycle.inc"
