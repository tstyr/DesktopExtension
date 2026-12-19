#pragma once
// App and the constants, types and helpers that its implementation files share.
#include "core/common.h"
#include "desktop/desktop.h"
#include "recovery/recovery.h"
#include "core/data_profile.h"
#include "services/services.h"
#include "app/panels/notice_view.h"
#include "services/config_effects.h"
#include "services/weather.h"
#include "desktop/widget.h"
#include "graphics/design.h"
#include "app/tool/settings_layout.h"
#include "graphics/capsule_trace.h"
#include "services/tray_apps.h"
#include "graphics/glass.h"
#include "graphics/crossfade.h"
#include "graphics/icon_images.h"
#include "services/system_data.h"
#include "services/audio_spectrum.h"
#include "graphics/thumbnails.h"
#include "services/search_logic.h"
#include "app/lifetime.h"
#include "graphics/control_input.h"
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <imm.h>
#include <propkey.h>
#include <shlwapi.h>
#include <gdiplus.h>
#include <uxtheme.h>
#include <wtsapi32.h>
#include <winrt/base.h>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <numeric>
#include <mutex>
#include <thread>
#include <unordered_map>
#include "app/panels/weather_art.h"
#include "app/panels/weather_chart.h"

// Defined by <oleacc.h>. main.cpp includes it after <initguid.h>, so this header includes neither.
struct IAccPropServices;

namespace dx {
inline constexpr wchar_t dockClass[] = L"DesktopExtension.Dock";
inline constexpr wchar_t dropdownClass[] = L"DesktopExtension.Dropdown";
inline constexpr wchar_t reserveClass[] = L"DesktopExtension.Reserve";
inline constexpr wchar_t tipClass[]=L"DesktopExtension.Tooltip";
inline constexpr wchar_t previewClass[] = L"DesktopExtension.Preview";
inline constexpr wchar_t settingsPaneClass[] = L"DesktopExtension.SettingsViewport";
inline constexpr wchar_t developmentBarProperty[] = L"DesktopExtension.DevelopmentProfile";
inline constexpr wchar_t instanceMutex[] = L"Local\\DesktopExtension.ShellHost";
inline constexpr std::array<std::wstring_view,27> routes{L"settings",L"search",L"apps",L"control",L"media",
    L"notifications",L"wallpaper",L"weather",L"monitor",L"mixer",L"gallery",L"dock",
    L"settings-general",L"settings-appearance",L"settings-bar",L"settings-dock",L"settings-wallpaper",
    L"settings-widgets",L"settings-media",L"settings-notifications",L"settings-weather",L"settings-monitor",
    L"settings-shortcuts",L"settings-performance",L"settings-recovery",L"settings-about",L"calendar"};
inline unsigned routeNumber(const std::wstring& name) {
    auto found=std::find(routes.begin(),routes.end(),name);
    return found==routes.end()?0u:static_cast<unsigned>(found-routes.begin())+1;
}
inline constexpr UINT slideFinished=WM_APP+23, radiosReady=WM_APP+24, filesReady=WM_APP+25, openSurface=WM_APP+27;
inline constexpr UINT appbarMessage = WM_APP + 20, appsReady = WM_APP + 21, restoreMessage = WM_APP + 22;
inline constexpr UINT gridImagesReady=WM_APP+28, dismissApps=WM_APP+29, trayAppsReady=WM_APP+30, toolFadeReady=WM_APP+32;
inline constexpr UINT_PTR animationTimer=1, tickTimer=2, refreshTimer=3, edgeTimer=4, saveTimer=5, frameTimer=6, searchTimer=7, exerciseTimer=8, toolTimer=9, dockTimer=10, mediaTimer=11;
inline constexpr UINT_PTR toolFadeTimer=12,dockPreviewTimer=14,spectrumTimer=15,trayHoverTimer=16;
inline constexpr int tooltipHeight=29;
inline constexpr int mediaTitleLeftInset=34,mediaTitleRightInset=32;
inline constexpr int detail=100, nav=200, setting=300, gridItemId=500, dockId=1000;
inline constexpr int galleryPageSize=6;
inline constexpr int gridMaxItems=24, gridInset=20, gridTop=118, gridSearchTop=60;
enum class Panel { closed, media, notice, control, monitor, calendar, wallpaper, weather, fresh, tray };
inline constexpr std::array modulePanels{Panel::closed,Panel::closed,Panel::media,Panel::closed,Panel::calendar,
    Panel::notice,Panel::control,Panel::wallpaper,Panel::weather};
inline constexpr int trayModule=10, trayButtonBase=1400, trayIconSlots=3;
inline constexpr int trayRowFirst=60, trayRows=6, trayNative=66, trayPrev=67, trayNext=68;
inline constexpr int calendarPrevious=34,calendarNext=35,calendarToday=36;
inline constexpr int weatherPanelInset=18,weatherPanelHeight=463,weatherFooterOffset=36;
inline constexpr int weatherEarlier=28,weatherLater=29;
enum class Tool { settings, search, apps };
inline const std::array<const wchar_t*,14> pages{L"一般", L"外観", L"トップバー", L"Dock", L"壁紙", L"ウィジェット", L"メディア",L"通知",L"天気",L"監視",L"ショートカット",L"パフォーマンス",L"互換性・復旧",L"情報"};
inline const std::array<const wchar_t*,9> modules{L"検索",L"タスクビュー",L"メディア",L"CPU / RAM",L"時計",L"通知",L"操作",L"壁紙",L"天気"};
using ui::Glyph;
using Palette=ui::Theme;
inline constexpr std::array<Glyph,9> moduleGlyphs{Glyph::search,Glyph::workspaces,Glyph::music,Glyph::chart,Glyph::clock,
    Glyph::bell,Glyph::controls,Glyph::wallpaper,Glyph::cloud};
inline constexpr std::array<Glyph,14> pageGlyphs{Glyph::settings,Glyph::palette,Glyph::controls,Glyph::apps,Glyph::wallpaper,
    Glyph::grid,Glyph::music,Glyph::bell,Glyph::cloud,Glyph::chart,Glyph::keyboard,Glyph::brightness,Glyph::shield,Glyph::info};
enum class ControlPage {overview,output,mixer,network,radio};
struct AsyncFileSearch {
    FileQueryResult result;
    std::wstring pendingQuery;
    unsigned long long completed{};
    bool running{};
};
struct AsyncSurface {
    std::mutex mutex;
    HWND owner{};
    RadioStatus radio;
    AsyncFileSearch exactFiles,substringFiles;
    unsigned long long generation{};
};
inline void fill(HDC dc, RECT rect, COLORREF color) {
    auto brush=CreateSolidBrush(color);
    FillRect(dc,&rect,brush);
    DeleteObject(brush);
}
inline void drawText(HDC dc, std::wstring_view value, RECT rect, HFONT font, COLORREF color, UINT flags) {
    auto old=SelectObject(dc,font);
    SetBkMode(dc,TRANSPARENT); SetTextColor(dc,color);
    DrawTextW(dc,value.data(),static_cast<int>(value.size()),&rect,flags|DT_NOPREFIX);
    SelectObject(dc,old);
}
inline void rounded(HDC dc,RECT r,int radius,COLORREF c,bool outline=false) {
    auto brush=CreateSolidBrush(c);
    auto pen=CreatePen(PS_SOLID,1,c);
    auto oldBrush=SelectObject(dc,outline ? GetStockObject(NULL_BRUSH) : brush);
    auto oldPen=SelectObject(dc,outline ? pen : GetStockObject(NULL_PEN));
    RoundRect(dc,r.left,r.top,r.right,r.bottom,radius*2,radius*2);
    SelectObject(dc,oldBrush); SelectObject(dc,oldPen);
    DeleteObject(brush); DeleteObject(pen);
}
inline void crop(HWND window,int w,int h,int radius) { ui::clipSurface(window,w,h,radius); }
inline std::wstring clockText(const SYSTEMTIME* local=nullptr) {
    wchar_t time[64]{};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT,0,local,L"HH':'mm",time,64);
    return time;
}
inline std::wstring pct(int value) { return value<0?L"—":std::to_wstring(value)+L"%"; }
inline std::wstring filename(const std::wstring& value) { return fs::path(value).filename().wstring(); }
inline std::wstring selectFile(HWND owner,const wchar_t* filter,bool save=false) {
    std::wstring value(32768,L'\0');
    OPENFILENAMEW of{sizeof(of)};
    of.hwndOwner=owner; of.lpstrFile=value.data(); of.nMaxFile=static_cast<DWORD>(value.size());
    of.lpstrFilter=filter; of.lpstrDefExt=save?L"json":nullptr;
    of.Flags=OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|(save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if (!(save?GetSaveFileNameW(&of):GetOpenFileNameW(&of))) {
        if (const auto error=CommDlgExtendedError()) {
            const auto message=L"ファイル選択画面でエラーが発生しました。\n"+errorHex(static_cast<HRESULT>(error));
            log(message);
            MessageBoxW(owner,message.c_str(),L"ファイルの選択",MB_OK|MB_ICONWARNING);
        }
        return {};
    }
    value.resize(wcslen(value.c_str()));
    return value;
}
inline bool isVideo(const std::wstring& path) {
    auto ext=fs::path(path).extension().wstring();
    constexpr std::wstring_view options[]{L".mp4",L".m4v",L".mov",L".webm",L".wmv",L".mkv",L".avi"};
    return std::any_of(std::begin(options),std::end(options),[&](auto option){return equal(ext,option);});
}
inline void activate(HWND window) {
    if (!IsWindow(window)) return;
    if (IsIconic(window)) ShowWindowAsync(window,SW_RESTORE);
    SetForegroundWindow(window);
}
struct Index {
    std::mutex mutex;
    std::condition_variable_any work;
    std::vector<AppItem> apps, menu;
    std::deque<std::wstring> pending, cachedOrder;
    std::unordered_map<std::wstring,std::shared_ptr<const DockImages::Image>> images;
    bool ready{}, imagesPosted{};
};
struct DockItem { std::wstring exe,name; std::vector<HWND> windows; };
struct Tooltip {
    HWND window{};
    ui::GlassSurface surface;
    std::array<std::wstring,2> lines;
    bool glass{};
};
struct AdditionalClock {
    std::wstring zoneId,name,time;
    DYNAMIC_TIME_ZONE_INFORMATION zone{};
    bool valid{};
};
struct BarItem { HWND button{}; int pos{},size{}; };
using ui::SettingsColumns;
struct SettingsRow {
    std::vector<HWND> controls;
    int height{};
    SettingsColumns columns{};
    bool grouped{};
};
struct SettingsPane {
    HWND window{};
    int scroll{}, extent{}, dragOffset{-1};
    bool scrollHover{};
    std::vector<RECT> sections, rules;
};
struct DropdownPose {double opacity{},offset{};};
struct DropdownMotion {
    DropdownPose from,to;
    int duration{},updates{};
    long long started{},last{};
    double maxInterval{};
};
inline void logCapsuleTrace(ui::CapsuleTrace* trace,std::wstring_view surface,std::wstring_view reason) {
    if(trace){
        const auto report=trace->finish(ticks(),reason,surface);
        if(!report.empty())log(report);
    }
}
// Helpers that more than one .inc file calls.
inline constexpr wchar_t buttonHover[] = L"DesktopExtension.ButtonHover";
template<class Paint>
void bufferedPaint(HDC target,const RECT& dirty,Paint paint) {
    if(IsRectEmpty(&dirty))return;
    HDC bufferDc{};
    const auto buffer=BeginBufferedPaint(target,&dirty,BPBF_COMPATIBLEBITMAP,nullptr,&bufferDc);
    if(!buffer){paint(target);return;}
    paint(bufferDc);
    EndBufferedPaint(buffer,TRUE);
}
inline constexpr int mediaSliderMax=1000;
inline constexpr int controlRowLeft=20,controlRowRight=410;
inline constexpr int controlVolumeTop=152,controlRowStep=51,controlRowHeight=44;
inline constexpr int controlSliderLeft=151,controlSliderWidth=211;
inline int mediaSliderValue(long long position,long long length) {
    return length>0?static_cast<int>(std::lround(mediaSliderMax*(static_cast<double>(position)/length))):0;
}
inline RECT symbolAt(int x,int y,int s) {return {x,y,x+s,y+s};}
inline Glyph networkGlyph(const RadioStatus& radio) {return radio.usesEthernet()?Glyph::ethernet:Glyph::wifi;}
inline void surfaceText(HDC dc,std::wstring_view text,RECT area,HFONT font,COLORREF color) {
    ui::label(dc,text,area,font,color,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
}
inline constexpr int settingsSidebar = 206;
inline bool matchesSearch(std::wstring_view text,const std::wstring& query) {
    return query.empty()||FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,text.data(),
        static_cast<int>(text.size()),query.c_str(),static_cast<int>(query.size()),nullptr,nullptr,nullptr,0)>=0;
}
class App {
public:
    Config cfg;
    bool safe{},noTaskbar{},exercise{},showSettings{},inspection{},softMaterial{},notificationProbe{},traceCapsule{};
    std::wstring testVideo,gameRule,testCity,initialRoute,reviewAssets;
    int run();
    static LRESULT CALLBACK callback(HWND window,UINT msg,WPARAM w,LPARAM l);
    ~App();
private:
    HWND bar{},dropdown{},dock{},reservedWindow{},tool{},preview{},list{},find{},toolList{},slider{},gameEdit{},ruleEdit{},cityEdit{};
    HPOWERNOTIFY displayNotice{};
    HWND dropdownHover{};
    Tooltip dockTip,trayTip;
    std::array<AdditionalClock,2> additionalClocks;
    bool refreshAdditionalClocks();
    int additionalClockCount() const;
    void updateCalendarClocks();
    ui::GlassSurface barSurface,dropdownSurface,dockSurface,toolSurface;
    // The settings window's previous look, kept above it while it redraws and then faded out or removed.
    ui::Crossfade toolFade;
    unsigned long long toolFadeStart{};
    int toolFadeLength{};
    bool toolFadePending{};
    void beginToolFade(int duration);
    void startToolFade();
    void animateToolFade();
    void endToolFade();
    COLORREF wallpaperTint{CLR_INVALID},albumTint{CLR_INVALID};
    std::wstring wallpaperSample;
    void refreshWallpaperTint();
    ui::Material materialFor(bool soft=false, bool media=false,float density=0) const;
    void syncSurface(HWND target);
    bool tracksButtonHover(HWND target) const;
    void placeTip(Tooltip& tip,int centerX,int y,int maxWidth);
    void hideTip(Tooltip& tip);
    void syncTip(Tooltip& tip);
    int currentBarRadius() const;
    HFONT hero{},mono{};
    HTHUMBNAIL thumbnail{};
    HWND previewImage{};
    HMONITOR monitor{};
    MONITORINFO screen{sizeof(screen)};
    RECT dockRect{},reservedRect{};
    HFONT font{},bold{},heading{},smallFont{};
    HBRUSH baseBrush{},cardBrush{},clearBrush{};
    COLORREF paintKey{ui::clearInk};
    unsigned dpi{96},taskbarCreated{};
    Recovery recovery;
    WindowTracker tracker;
    Metrics metrics;
    SystemTelemetry telemetry;
    ControlPage controlPage{ControlPage::overview};
    ControlPage requestedControlPage{ControlPage::overview};
    std::shared_ptr<AsyncSurface> async;
    RadioStatus radio;
    std::vector<AudioStream> audio;
    std::vector<Notice> visibleNotices;
    NoticeMode shownNoticeMode{};
    std::optional<std::uint64_t> noticeDismissedAt;
    std::vector<AppItem> recentApps;
    std::wstring latestSearch;
    bool searchSelectionExplicit{};
    bool filePending{},fileUnavailable{},indexReady{},toolClosing{};
    ULONGLONG toolStart{},dockStart{};
    RECT toolFinal{};
    double dockOffset{},dockFrom{},dockTo{};
    std::vector<double> magnification, magnifyFrom;
    ULONGLONG magnifyStart{};
    int dockHover{-1};
    ULONGLONG dockPreviewDue{};
    HWND dockForeground{},previewSource{};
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
    HFONT weatherTemperatureFont{};
    int weatherHourOffset{},weatherWheelRemainder{};
    std::unique_ptr<WeatherArt> weatherArt;
    std::unique_ptr<WeatherChart> weatherChart;
    ComPtr<IAccPropServices> weatherAccessibility;
    Index index;
    std::jthread indexWorker;
    ServiceSnapshot snapshot;
    Panel panel{Panel::closed};
    Panel requestedPanel{Panel::closed};
    DropdownMotion dropdownMotion;
    DropdownPose dropdownPose;
    RECT dropdownBounds{};
    int dropdownRadius{-1};
    int selectedModule{};
    ULONGLONG taskViewAt{};
    int panelModule{};
    std::chrono::year_month calendarMonth;
    bool refreshRadioPanel{};
    Tool toolType{Tool::settings};
    std::array<BarItem,9> barItems;
    std::array<BarItem,trayIconSlots+1> trayButtons;
    std::array<int,trayIconSlots> traySlots{-1,-1,-1};
    TrayApps trayApps;
    std::shared_ptr<const TraySnapshot> traySnapshot;
    HWND trayHoverTarget{};
    bool trayStarted{};
    int trayPage{},trayPageRows{};
    HWND moduleButton(int module) const;
    void syncTrayApps();
    void updateTrayApps();
    int measureTrayButtons(int total,int maximum);
    void createTrayButtons();
    void hoverTray(HWND control);
    void showTrayTip();
    const TrayItem* trayItem(int index) const;
    void trayBarCommand(int slot);
    void trayPanelCommand(int id,int event);
    void showSystemTray();
    void activateTrayItem(const TrayItem& item);
    void layoutTrayPanel(int w,int h);
    void drawTrayPanel(HDC dc,RECT area);
    bool drawTrayButton(const DRAWITEMSTRUCT& item,HWND parent,COLORREF background,bool focused,bool pressed,bool hover);
    bool trayContextMenu(HWND parent,HWND child,LPARAM position);
    std::vector<HWND> panelChildren,toolChildren,dockChildren;
    SettingsPane settingsBody, settingsNav;
    std::vector<SettingsRow> settingsRows;
    std::vector<HWND> settingsLinks;
    SIZE settingsSize{};
    int settingsBuiltPage{-1};
    bool settingsLayout{}, settingsBuilding{}, systemLight{true};
    void layoutSettings();
    void scrollSettings(SettingsPane& pane,int scroll);
    void ensureSettingVisible(HWND child);
    RECT settingsScrollTrack(const SettingsPane& pane) const;
    RECT settingsThumb(const SettingsPane& pane,RECT track) const;
    RECT settingsEditFrame(HWND edit) const;
    void drawSettingsEdit(HDC dc,HWND edit,const ui::Theme& theme) const;
    bool focusSettingsEditAt(HWND parent,POINT point) const;
    LRESULT settingsPaneMessage(SettingsPane& pane,UINT message,WPARAM w,LPARAM l);
    static LRESULT CALLBACK settingLabelSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    static LRESULT CALLBACK settingsSearchSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    std::vector<DockItem> dockItems;
    std::vector<AppItem> results;
    std::vector<unsigned> noticeIds;
    std::unordered_map<std::wstring,HICON> icons;
    DockImages dockImages;
    ComPtr<IStream> artStream;
    std::unique_ptr<Gdiplus::Bitmap> art;
    AudioSpectrum spectrum;
    SpectrumLevels spectrumLevels{};
    bool spectrumActive{};
    long long mediaSecond{-1};
    int measuredMediaWidth{};
    std::wstring measuredMediaTitle;
    void loadArtwork();
    void updateSpectrumActivity();
    void refreshSpectrum();
    void drawSpectrum(HDC dc,RECT bounds);
    long long mediaPosition() const;
    long long mediaSeekTarget(int sliderValue) const;
    void commitMediaSeek();
    void updateMediaControls();
    void updateMediaProgress(bool timelineChanged=false);
    void drawMediaDetails(HDC dc,RECT area);
    ui::CapsuleMotion motion;
    std::unique_ptr<ui::CapsuleTrace> capsuleTrace,dropdownTrace;
    ULONGLONG motionTickStarted{};
    Notice newest;
    std::wstring status,video,explorer,clock;
    int page{},scenarioStep{},gridPage{},galleryPage{},gridColumns{};
    int gridWheelRemainder{};
    struct GridFolder {
        AppItem item;
        int parentPage{};
        std::wstring parentQuery;
    };
    std::vector<HWND> gridButtons;
    std::vector<AppItem> gridMatches;
    std::vector<GridFolder> gridFolders;
    void filterGrid();
    void showGridPage(int offset=0);
    void showGridLocation(int targetPage,std::wstring query);
    void openGridItem(size_t at);
    void leaveGridFolder();
    void drawGridItem(const DRAWITEMSTRUCT& item);
    void positionGrid();
    unsigned displayHz{60};
    HANDLE frameClock{};
    long long motionStarted{},motionLast{},motionFrequency{},frameDue{};
    bool frameArmed{};
    int motionFrames{};
    double largestFrame{};
    int dragDock{-1};POINT dragOrigin{};bool dragActive{};
    std::vector<std::wstring> galleryDisplayed;
    ULONGLONG started{ticks()},edgeSince{},insideAt{},dismissAfter{},noticeUntil{},dockVisibleUntil{};
    bool registered{},shellHidden{},sessionRehide{},temporaryTray{},guard{},barGlass{},dropdownGlass{},dockGlass{},opaque{},contrast{},full{},locked{},screenOff{},sleeping{};
    bool dirtyConfig{},dockShown{},dockOverlap{},dockForced{},dockMenuOpen{},history{},exiting{},searchIndexStarted{};
    bool initialized{},closeRequested{},paintReady{};
    int p(int amount) const { return dip(amount,scaledDpi(dpi,cfg.uiScale)); }
    bool lightTheme() const { return cfg.systemTheme?systemLight:cfg.light; }
    Palette palette() const {
        const bool light=lightTheme();
        Palette color=light?ui::day:ui::night;
        const std::array<COLORREF,4> darkTints{ui::night.accent,RGB(164,214,235),RGB(236,202,151),RGB(212,200,246)};
        const std::array<COLORREF,4> lightTints{ui::day.accent,RGB(44,105,129),RGB(137,89,41),RGB(103,77,165)};
        color.accent=(light?lightTints:darkTints)[static_cast<size_t>(cfg.tint)];
        if(cfg.wallAccent&&wallpaperTint!=CLR_INVALID){
            color.accent=ui::mix(ui::mix(wallpaperTint,color.accent,.65),color.text,.26);
        }
        if(contrast){
            color.base=GetSysColor(COLOR_WINDOW);color.card=GetSysColor(COLOR_BTNFACE);color.text=GetSysColor(COLOR_WINDOWTEXT);
            color.quiet=color.text;color.accent=GetSysColor(COLOR_HOTLIGHT);color.sidebar=color.card;color.raised=color.card;
            color.hover=GetSysColor(COLOR_3DFACE);color.line=GetSysColor(COLOR_WINDOWTEXT);color.track=GetSysColor(COLOR_3DSHADOW);
        }
        color.focus=ui::mix(color.accent,color.text,.1);
        return color;
    }
    HWND window(const wchar_t* cls,const wchar_t* title,DWORD style,DWORD ex,int w=0,int h=0);
    HWND child(HWND parent,const wchar_t* cls,const wchar_t* value,int id,int x,int y,int w,int h,DWORD style,bool visible=true);
    HWND button(HWND parent,const wchar_t* text,int id,int x,int y,int w,int h=33);
    void init();
    void shutdown();
    void saveDirtyConfig();
    void display();
    void material();
    void reserve();
    void unreserve();
    void taskbar(bool hide,bool explicitlyRequested=false);
    void reconnect();
    void measureBar();
    void layoutBar(ui::CapsuleFrameSample* sample=nullptr);
    void animate();
    void scheduleFrame();
    void setPanel(Panel next,int module=0,ControlPage detailPage=ControlPage::overview);
    void changePanel(bool changingTab=false);
    void layoutDropdown();
    RECT placeDropdown(int w,int h) const;
    void alignDropdown();
    void presentDropdown(DropdownPose pose,ui::CapsuleFrameSample* sample=nullptr);
    void startDropdown(bool opening,bool changingTab=false);
    void animateDropdown(long long now);
    BYTE dropdownAlpha() const {return static_cast<BYTE>(std::lround(dropdownPose.opacity*255));}
    bool animationsEnabled() const;
    bool overDropdown(POINT position) const;
    int dropdownInset() const {return panel==Panel::fresh||panel==Panel::calendar||panel==Panel::weather||panel==Panel::tray?0:p(26);}
    RECT dropdownContent(RECT area) const {OffsetRect(&area,0,-dropdownInset());return area;}
    void panelWidgets(bool refresh=false);
    void mainCommand(int id);
    void panelCommand(int id,int event);
    void drawBar(HDC dc,RECT rect);
    void drawDropdown(HDC dc,RECT rect);
    void drawCalendar(HDC dc,RECT area);
    void changeCalendarMonth(int direction);
    void drawDock(HDC dc,RECT rect);
    void drawButton(const DRAWITEMSTRUCT& item,HWND parent);
    static LRESULT CALLBACK buttonSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    static LRESULT CALLBACK sliderSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);
    static LRESULT CALLBACK scrollSkin(HWND hwnd,UINT message,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context);

    void drawList(const DRAWITEMSTRUCT& item,HWND parent);
    void requestFiles(const std::wstring& input);
    void requestRadios();
    const wchar_t* networkSettingsLabel() const {
        return radio.usesEthernet()?L"Windows イーサネット設定を開く":L"Windows Wi-Fi 設定を開く";
    }
    void drawPanelContent(HDC dc,RECT area);
    void drawWeather(HDC dc,RECT area);
    int weatherY(int position,int panelHeight) const;
    RECT weatherHours(RECT area) const;
    int weatherHourCount(RECT area) const;
    void layoutWeatherHours(RECT area);
    void scrollWeatherHours(int step);
    bool weatherWheel(UINT message,WPARAM value,LPARAM position);
    void describeWeather();
    void animateTool();
    void closeTool();
    void animateDock();
    bool dockMotionEnabled() const;
    void updateDockHover();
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
    void flushSearch();
    void openResult();
    void indexApps();
    void refreshWindows();
    void layoutDock();
    void refreshDockVisibility();
    void selectDock(int at);
    void contextDock(int at);
    HWND dockPreviewSource() const;
    void showDockPreview();
    void closePreview();
    HICON icon(const std::wstring& path);
    void startVideo(const std::wstring& path);
    void addWallpaper(HWND owner);
    void applyWallpaper(const std::wstring& path,HWND owner,bool adding=false);
    void policy();
    void serviceChanged(WPARAM value);
    void updateWidgets();
    void timer(UINT_PTR id);
    LRESULT handle(HWND window,UINT msg,WPARAM w,LPARAM l);
};
}
