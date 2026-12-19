#include "app/app.h"
// After app.h, so that only the oleacc GUIDs are defined in this translation unit.
#include <initguid.h>
#include <oleacc.h>

namespace dx {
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
