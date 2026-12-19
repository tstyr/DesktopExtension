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
#include <initguid.h>
#include <oleacc.h>

namespace dx {
namespace {
constexpr wchar_t dockClass[] = L"DesktopExtension.Dock";
constexpr wchar_t dropdownClass[] = L"DesktopExtension.Dropdown";
constexpr wchar_t reserveClass[] = L"DesktopExtension.Reserve";
constexpr wchar_t tipClass[]=L"DesktopExtension.Tooltip";
constexpr wchar_t previewClass[] = L"DesktopExtension.Preview";
constexpr wchar_t settingsPaneClass[] = L"DesktopExtension.SettingsViewport";
constexpr wchar_t developmentBarProperty[] = L"DesktopExtension.DevelopmentProfile";
constexpr wchar_t instanceMutex[] = L"Local\\DesktopExtension.ShellHost";
constexpr std::array<std::wstring_view,27> routes{L"settings",L"search",L"apps",L"control",L"media",
    L"notifications",L"wallpaper",L"weather",L"monitor",L"mixer",L"gallery",L"dock",
    L"settings-general",L"settings-appearance",L"settings-bar",L"settings-dock",L"settings-wallpaper",
    L"settings-widgets",L"settings-media",L"settings-notifications",L"settings-weather",L"settings-monitor",
    L"settings-shortcuts",L"settings-performance",L"settings-recovery",L"settings-about",L"calendar"};
unsigned routeNumber(const std::wstring& name) {
    auto found=std::find(routes.begin(),routes.end(),name);
    return found==routes.end()?0u:static_cast<unsigned>(found-routes.begin())+1;
}
constexpr UINT slideFinished=WM_APP+23, radiosReady=WM_APP+24, filesReady=WM_APP+25, openSurface=WM_APP+27;
constexpr UINT appbarMessage = WM_APP + 20, appsReady = WM_APP + 21, restoreMessage = WM_APP + 22;
constexpr UINT gridImagesReady=WM_APP+28, dismissApps=WM_APP+29, trayAppsReady=WM_APP+30, toolFadeReady=WM_APP+32;
constexpr UINT_PTR animationTimer=1, tickTimer=2, refreshTimer=3, edgeTimer=4, saveTimer=5, frameTimer=6, searchTimer=7, exerciseTimer=8, toolTimer=9, dockTimer=10, mediaTimer=11;
constexpr UINT_PTR toolFadeTimer=12,dockPreviewTimer=14,spectrumTimer=15,trayHoverTimer=16;
constexpr int tooltipHeight=29;
constexpr int mediaTitleLeftInset=34,mediaTitleRightInset=32;
constexpr int detail=100, nav=200, setting=300, gridItemId=500, dockId=1000;
constexpr int galleryPageSize=6;
constexpr int gridMaxItems=24, gridInset=20, gridTop=118, gridSearchTop=60;
enum class Panel { closed, media, notice, control, monitor, calendar, wallpaper, weather, fresh, tray };
constexpr std::array modulePanels{Panel::closed,Panel::closed,Panel::media,Panel::closed,Panel::calendar,
    Panel::notice,Panel::control,Panel::wallpaper,Panel::weather};
constexpr int trayModule=10, trayButtonBase=1400, trayIconSlots=3;
constexpr int trayRowFirst=60, trayRows=6, trayNative=66, trayPrev=67, trayNext=68;
constexpr int calendarPrevious=34,calendarNext=35,calendarToday=36;
constexpr int weatherPanelInset=18,weatherPanelHeight=463,weatherFooterOffset=36;
constexpr int weatherEarlier=28,weatherLater=29;

#include "app/panels/weather_art.inc"
#include "app/panels/weather_chart.inc"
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
void crop(HWND window,int w,int h,int radius) { ui::clipSurface(window,w,h,radius); }
std::wstring clockText(const SYSTEMTIME* local=nullptr) {
    wchar_t time[64]{};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT,0,local,L"HH':'mm",time,64);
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
HWND App::window(const wchar_t* cls,const wchar_t* title,DWORD style,DWORD ex,int w,int h) {
    return CreateWindowExW(ex,cls,title,style,CW_USEDEFAULT,CW_USEDEFAULT,w,h,nullptr,nullptr,instance(),this);
}
HWND App::child(HWND parent,const wchar_t* cls,const wchar_t* value,int id,int x,int y,int w,int h,DWORD style,bool visible) {
    auto control=CreateWindowExW(0,cls,value,WS_CHILD|(visible?WS_VISIBLE:0)|style,p(x),p(y),p(w),p(h),parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance(),nullptr);
    if (control) SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    return control;
}
HWND App::button(HWND parent,const wchar_t* text,int id,int x,int y,int w,int h) {
    const DWORD style=BS_OWNERDRAW|WS_TABSTOP|BS_NOTIFY|(parent==bar?WS_CLIPSIBLINGS:0);
    auto handle=child(parent,L"BUTTON",text,id,x,y,w,h,style,true);
    if(handle) {
        SetWindowSubclass(handle,buttonSkin,1,reinterpret_cast<DWORD_PTR>(this));
    }
    return handle;
}
HICON App::icon(const std::wstring& path) {
    if (auto found=icons.find(path);found!=icons.end()) return found->second;
    if (icons.size()>=160 || path.empty()) return nullptr;
    return icons.emplace(path,targetIcon(path)).first->second;
}
int App::currentBarRadius() const {
    return p(ui::capsuleHeight)/2;
}
ui::Material App::materialFor(bool soft,bool media,float density) const {
    const auto c=palette();
    const bool light=lightTheme();
    auto tint=cfg.wallAccent&&wallpaperTint!=CLR_INVALID?wallpaperTint:ui::mix(c.base,c.accent,.25);
    if(media&&albumTint!=CLR_INVALID)tint=albumTint;
    const auto base=ui::mix(c.base,tint,media?.12:cfg.wallAccent?.045:.015);
    return {ui::mix(c.raised,tint,media?.21:.055),base,
            light?RGB(255,255,255):RGB(222,227,238),tint,light,soft||!cfg.glass,opaque,cfg.surfaceOpacity,density};
}
void App::refreshWallpaperTint() {
    if(!cfg.wallAccent||!thumbs)return;
    auto sample=cfg.video.empty()?cfg.image:cfg.video;
    if(sample.empty()){
        ComPtr<IDesktopWallpaper> desktop;
        if(SUCCEEDED(CoCreateInstance(CLSID_DesktopWallpaper,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&desktop)))){
            PWSTR path{};
            if(SUCCEEDED(desktop->GetWallpaper(nullptr,&path))&&path)sample=path;
            CoTaskMemFree(path);
        }
    }
    if(wallpaperSample==sample&&wallpaperTint!=CLR_INVALID)return;
    wallpaperSample=std::move(sample);
    const auto tinted=thumbs->tint(wallpaperSample);
    if(tinted!=wallpaperTint){wallpaperTint=tinted;material();}
}
void App::syncSurface(HWND target) {
    if(target==bar&&barGlass&&IsWindowVisible(bar)){
        if(!barSurface.sync(bar,currentBarRadius(),p(11),materialFor(),ui::SurfaceInput::aboveContent)){
            barGlass=false;
            barSurface.hide();
            SetLayeredWindowAttributes(bar,0,255,LWA_ALPHA);
            RedrawWindow(bar,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
            log(L"Capsule backing unavailable; clipped opaque fallback");
        }
    }else if(target==dropdown&&dropdownGlass&&IsWindowVisible(dropdown)){
        if(!dropdownSurface.sync(dropdown,p(cfg.corner),p(9),materialFor(false,panel==Panel::media,panel==Panel::weather?.90f:1.f),ui::SurfaceInput::behindContent,dropdownAlpha())){
            dropdownGlass=false;dropdownSurface.hide();SetLayeredWindowAttributes(dropdown,0,dropdownAlpha(),LWA_ALPHA);
            RedrawWindow(dropdown,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        }
    }else if(target==dock&&dockGlass&&IsWindowVisible(dock)){
        if(!dockSurface.sync(dock,p(24),p(11),materialFor(false,false,.16f),ui::SurfaceInput::behindContent)){
            dockGlass=false;InvalidateRect(dock,nullptr,FALSE);log(L"Dock backing unavailable; clipped opaque fallback");
        }
    }
    else if(target==tool && tool && !toolClosing)toolSurface.sync(tool,p(25),p(13),materialFor(true));
}
void App::material() {
    DWORD transparency=1,size=sizeof(transparency);
    HIGHCONTRASTW high{sizeof(high)};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(high),&high,0);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"EnableTransparency",RRF_RT_REG_DWORD,nullptr,&transparency,&size);
    DWORD appTheme=1;
    size=sizeof(appTheme);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&appTheme,&size);
    systemLight=appTheme!=0;
    contrast=(high.dwFlags&HCF_HIGHCONTRASTON)!=0;opaque=!transparency||contrast;
    paintKey=lightTheme()?RGB(242,244,247):RGB(36,39,45);
    auto set=[&](HWND surface) {
        if(!surface)return false;
        auto styles=GetWindowLongPtrW(surface,GWL_EXSTYLE);
        SetWindowLongPtrW(surface,GWL_EXSTYLE,styles|WS_EX_LAYERED);
        DWM_WINDOW_CORNER_PREFERENCE corners=DWMWCP_DONOTROUND;
        DwmSetWindowAttribute(surface,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof(corners));
        const auto backdrop=DWMSBT_NONE;
        DwmSetWindowAttribute(surface,DWMWA_SYSTEMBACKDROP_TYPE,&backdrop,sizeof(backdrop));
        const MARGINS margins{};
        DwmExtendFrameIntoClientArea(surface,&margins);
        const bool keyed=SetLayeredWindowAttributes(surface,paintKey,0,LWA_COLORKEY)!=FALSE;
        SetWindowPos(surface,nullptr,0,0,0,0,SWP_NOZORDER|SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_FRAMECHANGED);
        RedrawWindow(surface,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        return keyed;
    };
    barGlass=set(bar);dropdownGlass=set(dropdown);dockGlass=set(dock);
    if(dropdownGlass)SetLayeredWindowAttributes(dropdown,paintKey,dropdownAlpha(),LWA_COLORKEY|LWA_ALPHA);
    syncSurface(bar); syncSurface(dropdown); syncSurface(dock); syncSurface(tool);
    log(barGlass?L"Glass PBGRA surface; keyed Win32 content":L"Glass surface unavailable; opaque content fallback");
    if(baseBrush)DeleteObject(baseBrush);
    if(cardBrush)DeleteObject(cardBrush);
    baseBrush=CreateSolidBrush(palette().base);cardBrush=CreateSolidBrush(palette().card);
    if(clearBrush)DeleteObject(clearBrush);
    clearBrush=CreateSolidBrush(paintKey);
    syncTip(dockTip);syncTip(trayTip);
    if(preview)InvalidateRect(preview,nullptr,FALSE);
    if(tool)RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_ERASE);
}
void App::display() {
    auto old=screen.rcMonitor;
    monitor=MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    GetMonitorInfoW(monitor,&screen);
    MONITORINFOEXW output{};output.cbSize=sizeof(output);
    if(GetMonitorInfoW(monitor,&output)){
        DEVMODEW mode{};mode.dmSize=sizeof(mode);
        if(EnumDisplaySettingsW(output.szDevice,ENUM_CURRENT_SETTINGS,&mode)&&mode.dmDisplayFrequency>=30)
            displayHz=mode.dmDisplayFrequency;
    }
    auto found=GetDpiForWindow(bar); dpi=found?found:96;
    auto make=[&](int size,int weight) {return CreateFontW(-p(size),0,0,0,weight,FALSE,FALSE,FALSE,
        DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,cfg.face.empty()?L"Segoe UI":cfg.face.c_str());};
    auto oldFonts=std::array{font,bold,smallFont,heading,hero,mono,weatherTemperatureFont};
    font=make(14,FW_NORMAL);bold=make(14,FW_SEMIBOLD);smallFont=make(12,FW_NORMAL);
    heading=make(20,FW_SEMIBOLD);hero=make(29,FW_SEMIBOLD);
    weatherTemperatureFont=make(40,FW_SEMIBOLD);
    mono=CreateFontW(-p(13),0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
        CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,FIXED_PITCH,L"Cascadia Mono");
    measuredMediaWidth=0;
    for (auto& item:barItems) if(item.button) SendMessageW(item.button,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    for(const auto& item:trayButtons)if(item.button)SendMessageW(item.button,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    hoverTray(nullptr);
    for (HWND ctrl:dockChildren) SendMessageW(ctrl,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
    if (tool) buildTool();
    if (panel!=Panel::closed) panelWidgets(true);
    for (auto handle:oldFonts) if(handle) DeleteObject(handle);
    MONITORINFOEXW mi{}; mi.cbSize=sizeof(mi); GetMonitorInfoW(monitor,&mi);
    DEVMODEW mode{}; mode.dmSize=sizeof(mode); EnumDisplaySettingsW(mi.szDevice,ENUM_CURRENT_SETTINGS,&mode);
    log(L"Display "+std::to_wstring(width(screen.rcMonitor))+L"x"+std::to_wstring(height(screen.rcMonitor))+
        L" dpi="+std::to_wstring(dpi)+L" refresh="+std::to_wstring(mode.dmDisplayFrequency));
    reserve();
    measureBar(); layoutBar(); layoutDropdown(); layoutDock();
    RedrawWindow(bar,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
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
void App::taskbar(bool hide,bool explicitlyRequested) {
    if (!hide) {
        restoreTaskbar(explicitlyRequested); shellHidden=false; temporaryTray=true; layoutDock();
        if(trayStarted)trayApps.refresh();
        return;
    }
    if (safe||noTaskbar||shellHidden) return;
    guard=recovery.start(); // Keeps a running guard; replaces one that exited since the last tick.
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
    if(trayStarted)trayApps.refresh();
    restoreTaskbar(); shellHidden=false;
    registered=false; reservedRect={}; reserve();
    // An exited guard is left to the periodic check, which shows the tray instead of replacing the guard.
    if (cfg.hideTaskbar&&!temporaryTray&&(!guard||recovery.healthy())) taskbar(true);
    if (wallpaper&&!video.empty()&&(!wallpaper->active()||!wallpaper->reconnect(screen.rcMonitor))) {
        auto path=video; startVideo(path);
    }
}
void logCapsuleTrace(ui::CapsuleTrace* trace,std::wstring_view surface,std::wstring_view reason) {
    if(trace){
        const auto report=trace->finish(ticks(),reason,surface);
        if(!report.empty())log(report);
    }
}

void App::measureBar() {
    constexpr int iconButtonWidth=44;
    const auto previous=barItems;
    const auto previousTray=trayButtons;
    const auto& media=snapshot.media;
    clock=clockText();
    auto clockCaption=clock;
    for(const auto& entry:additionalClocks)if(!entry.time.empty())clockCaption+=L"、"+entry.name+L" "+entry.time;
    const std::array<std::wstring,9> captions{L"検索",L"タスクビュー",
        media.title.empty()?L"メディア":media.title,
        L"CPU "+pct(metrics.cpu)+L"   RAM "+pct(metrics.ram),clockCaption,
        snapshot.notices.empty()?L"通知":L"通知 "+std::to_wstring(snapshot.notices.size()),L"操作",L"壁紙",forecast.current.empty()?L"天気":forecast.current};
    if(!measuredMediaWidth||measuredMediaTitle!=media.title){
        measuredMediaTitle=media.title;
        const int titleWidth=MulDiv(ui::textWidth(media.title,font),96,std::max(1,p(96)));
        measuredMediaWidth=media.title.empty()?iconButtonWidth:
            std::clamp(titleWidth+mediaTitleLeftInset+mediaTitleRightInset+2,79,207);
    }
    const int clockWidth=additionalClockCount()>1?114:86;
    const std::array<int,9> spans{iconButtonWidth,iconButtonWidth,measuredMediaWidth,99,clockWidth,48,iconButtonWidth,iconButtonWidth,108};
    const int maximum=std::max(p(160),std::min(p(960),width(screen.rcMonitor)-p(32)));
    const bool reserveTray=trayStarted&&maximum>=p(clockWidth+iconButtonWidth+cfg.spacing*2+38);
    const int regularMaximum=maximum-(reserveTray?p(38):0);
    int total=p(cfg.spacing*2);
    for (size_t i=0;i<barItems.size();++i) {
        auto& item=barItems[i]; item.size=0;
        if (item.button&&windowText(item.button)!=captions[i]) SetWindowTextW(item.button,captions[i].c_str());
    }
    auto add=[&](int id) {
        auto& item=barItems[id-1];
        if (item.size||total+p(spans[id-1])>regularMaximum) return;
        item.pos=total-p(cfg.spacing); item.size=p(spans[id-1]); total+=item.size;
    };
    const int expected=std::accumulate(cfg.modules.begin(),cfg.modules.end(),p(20),[&](int n,int id){return n+p(spans[id-1]);});
    if (expected>regularMaximum) {add(5);add(7);}
    for (int id:cfg.modules) {
        if ((id==3&&!cfg.showMedia)||(id==4&&!cfg.showMetrics)||(id==6&&!cfg.showNotifications)||(id==9&&!cfg.weatherBar)) continue;
        add(id);
    }
    add(5);add(7);
    total=measureTrayButtons(total,maximum);
    if(motion.targetWidth()==total&&(!motion.active()||animationsEnabled())){
        const auto samePlacement=[](const auto& a,const auto& b){return a.pos==b.pos&&a.size==b.size;};
        const bool moved=!std::equal(previous.begin(),previous.end(),barItems.begin(),samePlacement)||
            !std::equal(previousTray.begin(),previousTray.end(),trayButtons.begin(),samePlacement);
        if(moved)layoutBar();
        return;
    }

    logCapsuleTrace(capsuleTrace.get(),L"bar",L"retargeted");
    motion.retarget(total,ui::widthDuration,animationsEnabled());
    if(!motion.active()){
        layoutBar();
        return;
    }
    LARGE_INTEGER stamp{};
    motionStarted=motionFrequency&&QueryPerformanceCounter(&stamp)?stamp.QuadPart:0;
    motionLast=motionStarted;
    motionTickStarted=ticks();
    motionFrames=0;largestFrame=0;
    if(capsuleTrace)capsuleTrace->begin(motionTickStarted);
    scheduleFrame();
}
void App::layoutBar(ui::CapsuleFrameSample* sample) {
    const int w=motion.currentWidth(),h=p(ui::capsuleHeight);
    if(!w)return;
    const auto layoutStart=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
    const int x=screen.rcMonitor.left+(width(screen.rcMonitor)-w)/2,y=screen.rcMonitor.top+p(ui::topInset);
    const RECT bounds{x,y,x+w,y+h};
    RECT old{};GetWindowRect(bar,&old);
    const bool resized=width(old)!=w||height(old)!=h;
    const auto paintBefore=sample?sample->paintMs:0.;
    if(!EqualRect(&old,&bounds)){
        SetWindowPos(bar,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_NOOWNERZORDER|(resized?SWP_NOCOPYBITS:0));
        if(resized)ui::clipSurface(bar,w,h,currentBarRadius(),false);
        const auto surfaceStart=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
        syncSurface(bar);
        if(sample)sample->surfaceMs=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-surfaceStart);
    }
    struct Placement { HWND window; RECT bounds; UINT flags; };
    std::array<Placement,modules.size()+trayIconSlots+1> placements{};
    size_t count{};
    RECT dirty{};
    constexpr UINT moveFlags=SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOCOPYBITS|SWP_NOREDRAW;
    const auto place=[&](const BarItem& item){
        if(!item.button)return;
        const int left=item.pos+(w-motion.targetWidth())/2;
        const bool visible=item.size&&left>=p(3)&&left+item.size<=w-p(3);
        const bool wasVisible=(GetWindowLongPtrW(item.button,GWL_STYLE)&WS_VISIBLE)!=0;
        if(!visible&&!wasVisible)return;
        RECT previous{};GetWindowRect(item.button,&previous);
        MapWindowPoints(HWND_DESKTOP,bar,reinterpret_cast<POINT*>(&previous),2);
        if(!visible){
            placements[count++]={item.button,previous,moveFlags|SWP_HIDEWINDOW|SWP_NOMOVE|SWP_NOSIZE};
            UnionRect(&dirty,&dirty,&previous);
            return;
        }
        const RECT next{left,0,left+item.size,h};
        if(wasVisible&&EqualRect(&previous,&next))return;
        placements[count++]={item.button,next,moveFlags|(wasVisible?0u:SWP_SHOWWINDOW)};
        if(wasVisible)UnionRect(&dirty,&dirty,&previous);
        UnionRect(&dirty,&dirty,&next);
    };
    for(const auto& item:barItems)place(item);
    for(const auto& item:trayButtons)place(item);
    if(count){
        auto batch=BeginDeferWindowPos(static_cast<int>(count));
        for(size_t i=0;batch&&i<count;++i){
            const auto& [window,area,flags]=placements[i];
            batch=DeferWindowPos(batch,window,nullptr,area.left,area.top,width(area),height(area),flags);
        }
        if(!batch||!EndDeferWindowPos(batch)){
            for(size_t i=0;i<count;++i){
                const auto& [window,area,flags]=placements[i];
                SetWindowPos(window,nullptr,area.left,area.top,width(area),height(area),flags);
            }
        }
    }
    // Child pixels in the composited bar can survive a move. Repaint the vacated and new areas
    // after the final geometry is in place, before presenting another animation frame.
    if(resized||count)RedrawWindow(bar,resized?nullptr:&dirty,nullptr,
        RDW_INVALIDATE|RDW_NOERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
    alignDropdown();
    updateSpectrumActivity();
    if(sample)sample->layoutMs=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-layoutStart)
        -sample->surfaceMs-(sample->paintMs-paintBefore);
}
void App::scheduleFrame() {
    if(frameArmed)return;
    LARGE_INTEGER now{};
    if(frameClock&&motionFrequency&&QueryPerformanceCounter(&now)){
        const auto period=std::max(1LL,motionFrequency/std::max(30u,displayHz));
        if(!frameDue)frameDue=now.QuadPart+period;
        else if(frameDue<=now.QuadPart)frameDue+=((now.QuadPart-frameDue)/period+1)*period;
        LARGE_INTEGER due{};
        due.QuadPart=-std::max(1LL,(frameDue-now.QuadPart)*10'000'000/motionFrequency);
        if(SetWaitableTimer(frameClock,&due,0,nullptr,nullptr,FALSE)){
            frameArmed=true;
            return;
        }
        CloseHandle(frameClock);frameClock=nullptr;
    }
    frameArmed=SetTimer(bar,animationTimer,8,nullptr)!=0;
    if(!frameArmed)log(L"Capsule timer unavailable");
}
void App::animate() {
    frameArmed=false;
    KillTimer(bar,animationTimer);
    LARGE_INTEGER frame{};
    const bool hasCounter=motionFrequency&&QueryPerformanceCounter(&frame);
    if(motion.active()){
        const bool timed=hasCounter&&motionStarted;
        const double age=timed?1000.0*(frame.QuadPart-motionStarted)/motionFrequency:static_cast<double>(ticks()-motionTickStarted);
        if(timed&&motionLast&&motionFrames)largestFrame=std::max(largestFrame,1000.0*(frame.QuadPart-motionLast)/motionFrequency);
        motionLast=frame.QuadPart;++motionFrames;
        motion.advance(age);
        layoutBar(capsuleTrace?capsuleTrace->beginFrame(age):nullptr);
        if(!motion.active()){
            logCapsuleTrace(capsuleTrace.get(),L"bar",L"settled");
            log(L"Capsule settled "+std::to_wstring(motion.currentWidth())+L"x"+std::to_wstring(p(ui::capsuleHeight))+
                L" in "+std::to_wstring(static_cast<int>(age))+L" ms; frames="+std::to_wstring(motionFrames)+
                L"; largest interval="+std::to_wstring(static_cast<int>(std::round(largestFrame)))+L" ms");
        }
    }
    if(hasCounter)animateDropdown(frame.QuadPart);
    if(motion.active()||dropdownMotion.started)scheduleFrame();
    else frameDue=0;
}
void App::mainCommand(int id) {
    switch(id) {
    case 1: showTool(Tool::search); break;
    case 2:{
        const auto now=ticks();
        if(taskViewAt&&now-taskViewAt<GetDoubleClickTime())break;
        setPanel(Panel::closed);
        // Invoke Task View through the same shortcut as the Windows keyboard.
        INPUT keys[4]{};
        for(auto& key:keys)key.type=INPUT_KEYBOARD;
        keys[0].ki={VK_LWIN,0,KEYEVENTF_EXTENDEDKEY,0,0};
        keys[1].ki.wVk=VK_TAB;
        keys[2].ki={VK_TAB,0,KEYEVENTF_KEYUP,0,0};
        keys[3].ki={VK_LWIN,0,KEYEVENTF_EXTENDEDKEY|KEYEVENTF_KEYUP,0,0};
        const UINT sent=SendInput(4,keys,sizeof(INPUT));
        if(sent==4)taskViewAt=now;
        else {
            const DWORD error=GetLastError();
            // If only part of the shortcut was accepted, release the keys it pressed.
            if(sent==2)SendInput(2,keys+2,sizeof(INPUT));
            else if(sent>0)SendInput(1,keys+3,sizeof(INPUT));
            log(L"Task View keyboard shortcut failed: "+std::to_wstring(error));
        }
        break;
    }
    case 4:{
        setPanel(Panel::closed);
        wchar_t directory[MAX_PATH]{};
        const auto size=GetSystemDirectoryW(directory,static_cast<UINT>(std::size(directory)));
        if(size&&size<std::size(directory))launchTarget((fs::path(directory)/L"Taskmgr.exe").wstring());
        else log(L"Task Manager launch failed: Windows system directory unavailable");
        break;
    }
    default:{
        const auto selected=modulePanels[id-1];
        setPanel(id==selectedModule?Panel::closed:selected,id);
        break;
    }
    }
}
void App::startVideo(const std::wstring& path) {
    if (!wallpaper) return;
    video=path;
    KillTimer(bar,frameTimer);
    if (path.empty()) {wallpaper->close();status=L"静止画を表示中";}
    else if (wallpaper->open(path,screen.rcMonitor)) status=L"動画を準備中";
    else status=wallpaper->status();
    if(panel==Panel::wallpaper)InvalidateRect(dropdown,nullptr,FALSE);
}
void App::addWallpaper(HWND owner) {
    auto path=selectFile(owner,L"壁紙\0*.jpg;*.jpeg;*.png;*.bmp;*.mp4;*.webm;*.mkv;*.mov;*.wmv;*.m4v;*.avi\0すべて\0*.*\0");
    if (!path.empty()) applyWallpaper(path,owner,true);
}
void App::applyWallpaper(const std::wstring& path,HWND owner,bool adding) {
    if (path.empty()) return;
    std::wstring error;
    if (isVideo(path)) {
        startVideo(path);
        if (wallpaper&&wallpaper->active()) cfg.video=path;
        else {
            error=wallpaper?status:L"動画壁紙を開始できませんでした。";
            video.clear();
            if (!cfg.video.empty()) {
                cfg.video.clear();
                dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);
            }
        }
    } else {
        const auto hr=Wallpaper::staticImage(path,monitor);
        if (FAILED(hr)) {
            error=L"静止画を適用できませんでした。 "+errorHex(hr);
            status=error;
            if(panel==Panel::wallpaper)InvalidateRect(dropdown,nullptr,FALSE);
        } else {
            cfg.image=path;cfg.video.clear();startVideo({});refreshWallpaperTint();
        }
    }
    if (adding||error.empty()) {
        std::erase(cfg.gallery,path);cfg.gallery.insert(cfg.gallery.begin(),path);
        if (cfg.gallery.size()>80) cfg.gallery.pop_back();
        dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);
        if (panel==Panel::wallpaper) {panelWidgets();layoutDropdown();}
        if (tool&&toolType==Tool::settings&&page==4) {
            if (adding) {
                const auto favorite=[&](const auto& item) {
                    return std::find(cfg.favorites.begin(),cfg.favorites.end(),item)!=cfg.favorites.end();
                };
                const auto position=favorite(path)?0:std::count_if(cfg.gallery.begin(),cfg.gallery.end(),favorite);
                galleryPage=static_cast<int>(position/galleryPageSize);
                galleryChoice=static_cast<int>(position%galleryPageSize);
            }
            buildTool();
        }
    }
    if (!error.empty()) {
        log(L"Wallpaper "+error);
        if (adding) error=L"ギャラリーに追加しました。\n"+error;
        MessageBoxW(owner,error.c_str(),L"壁紙",MB_OK|MB_ICONWARNING);
    }
}
void App::policy() {
    auto active=GetForegroundWindow();
    const bool foregroundFull=tracker.fullscreen(active);
    const bool monitorFull=foregroundFull&&MonitorFromWindow(active,MONITOR_DEFAULTTONULL)==monitor;
    const bool suppress=monitorFull||locked||screenOff||sleeping;
    if (full!=suppress) {
        full=suppress;
        ShowWindow(bar,full?SW_HIDE:SW_SHOWNOACTIVATE);
        if(full){hoverTray(nullptr);barSurface.hide();dockSurface.hide();setPanel(Panel::closed);}
        else syncSurface(bar);
        if (full) closePreview();
        updateSpectrumActivity();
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
    albumTint=CLR_INVALID;
    art.reset();
    artStream.Reset();
    if(snapshot.media.artwork.empty())return;
    artStream.Attach(SHCreateMemStream(snapshot.media.artwork.data(),static_cast<UINT>(snapshot.media.artwork.size())));
    if(artStream){
        auto bitmap=std::make_unique<Gdiplus::Bitmap>(artStream.Get());
        if(bitmap->GetLastStatus()==Gdiplus::Ok){
            unsigned r=0,g=0,b=0,n=0;
            for(unsigned y=1;y<7;++y)for(unsigned x=1;x<7;++x){
                Gdiplus::Color pixel;
                if(bitmap->GetPixel(bitmap->GetWidth()*x/7,bitmap->GetHeight()*y/7,&pixel)==Gdiplus::Ok&&pixel.GetA()>160){
                    r+=pixel.GetR();g+=pixel.GetG();b+=pixel.GetB();++n;
                }
            }
            if(n)albumTint=RGB(r/n,g/n,b/n);
            art=std::move(bitmap);
        }
    }
}
void App::drawArtwork(HDC dc,RECT r) {
    if(!art||!RectVisible(dc,&r))return;
    const auto w=art->GetWidth(),h=art->GetHeight();
    if(!w||!h)return;
    Gdiplus::Graphics graphics(dc);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::GraphicsPath mask;const auto side=static_cast<float>(std::min(width(r),height(r)));
    const auto d=std::max(2.f,side*.23f);
    const float left=static_cast<float>(r.left),top=static_cast<float>(r.top);
    mask.AddArc(left,top,d,d,180,90);mask.AddArc(r.right-d,top,d,d,270,90);
    mask.AddArc(r.right-d,r.bottom-d,d,d,0,90);mask.AddArc(left,r.bottom-d,d,d,90,90);mask.CloseFigure();
    const float scale=std::max(width(r)/static_cast<float>(w),height(r)/static_cast<float>(h));
    const float x=left+(width(r)-w*scale)*.5f,y=top+(height(r)-h*scale)*.5f;
    Gdiplus::ImageAttributes attributes;
    attributes.SetWrapMode(Gdiplus::WrapModeTileFlipXY);
    Gdiplus::TextureBrush texture(art.get(),Gdiplus::Rect(0,0,static_cast<int>(w),static_cast<int>(h)),&attributes);
    Gdiplus::Matrix transform(scale,0,0,scale,x,y);
    texture.SetTransform(&transform);
    graphics.FillPath(&texture,&mask);
}
#include "app/surface_ui.inc"
#include "app/panels/weather_ui.inc"
#include "app/panels/dropdown.inc"
#include "app/panels/calendar_ui.inc"
#include "app/panels/panels_ui.inc"
#include "app/bar/tray_ui.inc"
#include "app/dock/dock_ui.inc"
#include "app/tool/settings_ui.inc"
#include "app/lifecycle.inc"
