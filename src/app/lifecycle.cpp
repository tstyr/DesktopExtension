#include "app/app.h"
#include <oleacc.h>

namespace dx {
void App::updateWidgets() {
    const ULONGLONG now=ticks();
    static ULONGLONG retry{};
    if(now<retry)return;
    WidgetState state{cfg.clockWidget,cfg.statsWidget,cfg.weatherWidget,cfg.widgetTransparent,cfg.widgetCorner,cfg.widgetOpacity,
        forecast.current.empty()?L"未取得":forecast.current,L"CPU "+pct(metrics.cpu)+L"   RAM "+pct(metrics.ram)};
    if(!widgets.update(screen.rcMonitor,dpi,state)){
        retry=now+10000;
        log(L"Widget desktop attachment unavailable");
    }
}
void App::serviceChanged(WPARAM reason) {
    if(reason==4&&weather){
        forecast=weather->values();measureBar();updateWidgets();InvalidateRect(bar,nullptr,FALSE);
        if(panel==Panel::weather)layoutDropdown();
        if(tool&&toolType==Tool::settings&&page==8&&GetFocus()!=cityEdit)buildTool();
        return;
    }
    if(!services)return;
    auto next=services->snapshot();
    const bool playbackChanged=next.media.playing!=snapshot.media.playing;
    const bool titleChanged=next.media.title!=snapshot.media.title;
    const bool mediaDetailsChanged=titleChanged||next.media.artist!=snapshot.media.artist||next.media.app!=snapshot.media.app;
    const bool timelineChanged=next.media.length!=snapshot.media.length||next.media.start!=snapshot.media.start;
    const bool cancelSeek=panel==Panel::media&&slider&&GetCapture()==slider&&
        (timelineChanged||next.media.item!=snapshot.media.item||!next.media.canSeek());
    const bool artChanged=next.media.artwork!=snapshot.media.artwork;
    // The bell's caption follows the notice count, but its badge is drawn from unread.
    if(next.unread!=snapshot.unread)InvalidateRect(barItems[5].button,nullptr,FALSE);
    snapshot=std::move(next);
    if(cancelSeek)ReleaseCapture();
    if(artChanged){
        const auto oldTint=albumTint;
        loadArtwork();
        if(panel==Panel::media&&oldTint!=albumTint)syncSurface(dropdown);
    }
    if(artChanged||playbackChanged||titleChanged)InvalidateRect(barItems[2].button,nullptr,FALSE);
    if(playbackChanged||titleChanged)updateSpectrumActivity();
    if(reason==3&&requestedPanel==Panel::closed&&panel==Panel::closed&&!full&&cfg.showNotifications&&!snapshot.notices.empty()){
        newest=snapshot.notices.front();
        DWORD length=5;SystemParametersInfoW(SPI_GETMESSAGEDURATION,0,&length,0);
        noticeUntil=ticks()+static_cast<ULONGLONG>(std::max(5UL,length))*1000;
        setPanel(Panel::fresh);
    }
    if(panel==Panel::media){
        updateMediaControls();
        updateMediaProgress(timelineChanged);
        if(artChanged||mediaDetailsChanged)InvalidateRect(dropdown,nullptr,FALSE);
    }else if(panel==Panel::notice&&reason!=1){
        // Marking read or an unchanged sync only repaints; compare with what the controls actually show.
        if(!GetCapture()&&(noticeMode(snapshot)!=shownNoticeMode||!sameNotices(noticeRows(snapshot,history),visibleNotices))){
            panelWidgets(true);layoutDropdown();
        }else InvalidateRect(dropdown,nullptr,FALSE);
    }
    if(reason!=1||titleChanged)measureBar();
}
void App::timer(UINT_PTR id) {
    switch(id) {
    case animationTimer:animate();break;
    case dockPreviewTimer:
        updateDockHover();
        if(dockPreviewDue&&ticks()>=dockPreviewDue){
            dockPreviewDue=0;
            KillTimer(bar,dockPreviewTimer);
            showDockPreview();
        }
        break;
    case toolTimer:animateTool();break;
    case toolFadeTimer:animateToolFade();break;
    case dockTimer:animateDock();break;
    case mediaTimer:if(panel==Panel::media)updateMediaProgress();break;
    case spectrumTimer:refreshSpectrum();break;
    case trayHoverTimer:KillTimer(bar,trayHoverTimer);showTrayTip();break;
    case tickTimer:{
        if(refreshRadioPanel&&!dropdownMotion.started&&!GetCapture()){
            refreshRadioPanel=false;
            if(panel==Panel::control&&controlPage==ControlPage::overview){panelWidgets();layoutDropdown();}
        }
        if(guard){
            recovery.heartbeat();
            if(!recovery.healthy()){
                recovery.stop();guard=false;
                guardExited(shellHidden,sessionRehide,[]{return restoreTaskbar();},[this]{taskbar(false);});
                log(L"Guard exited; safe taskbar restored");
            }
        }
        if(cfg.showMetrics||cfg.statsWidget||panel==Panel::monitor)metrics.sample();
        if(panel==Panel::monitor&&!dropdownMotion.started)telemetry.update(true);
        if(cfg.clockWidget||cfg.statsWidget||cfg.weatherWidget) updateWidgets();
        auto currentClock=clockText();
        const auto secondaryVisible=cfg.showMetrics&&std::find(cfg.modules.begin(),cfg.modules.end(),4)!=cfg.modules.end();
        const bool minuteChanged=clock!=currentClock;
        if(minuteChanged)updateCalendarClocks();
        if(secondaryVisible||minuteChanged||panel==Panel::monitor)measureBar();
        if(panel==Panel::calendar&&minuteChanged)InvalidateRect(dropdown,nullptr,FALSE);
        if(panel==Panel::monitor)InvalidateRect(dropdown,nullptr,FALSE);
        policy();
        updateSpectrumActivity();
        if(panel==Panel::fresh&&ticks()>=noticeUntil){
            POINT cursor{};GetCursorPos(&cursor);
            if(!overDropdown(cursor))setPanel(Panel::closed);
        }
        static unsigned counter{};
        if(++counter%5==0){
            reconnect();refreshWindows();
            if(services)services->checkPermission();
            if(weather&&(cfg.weatherBar||cfg.weatherWidget))weather->update(cfg.city);
        }
        break;
    }
    case refreshTimer:
        if(!dropdownMotion.started){KillTimer(bar,refreshTimer);refreshWindows();}
        break;
    case edgeTimer:{
        POINT mouse{};GetCursorPos(&mouse);
        const auto now=ticks();
        const bool inside=dockShown&&PtInRect(&dockRect,mouse);
        if(inside)insideAt=now;
        const int edge=(shellHidden?screen.rcMonitor.bottom:screen.rcWork.bottom);
        const bool atEdge=mouse.y>=edge-p(3)&&mouse.y<edge&&mouse.x>=dockRect.left&&mouse.x<dockRect.right;
        if(atEdge&&dockOverlap&&!cfg.dockAlways&&!full){
            if(!edgeSince)edgeSince=now;
            if(now-edgeSince>=120&&!dockForced){dockForced=true;insideAt=now;refreshDockVisibility();}
        }else edgeSince=0;
        if(dockForced&&!atEdge&&!inside&&!dockMenuOpen&&now>=dockVisibleUntil&&now-insideAt>=400){dockForced=false;refreshDockVisibility();}
        if(requestedPanel!=Panel::closed&&requestedPanel!=Panel::fresh&&now>dismissAfter&&(GetAsyncKeyState(VK_LBUTTON)&0x8000)&&!GetCapture()){
            RECT bounds{};GetWindowRect(bar,&bounds);
            if(!PtInRect(&bounds,mouse)&&!overDropdown(mouse)&&IsWindowEnabled(dropdown))
                setPanel(Panel::closed);
        }
        break;
    }
    case saveTimer:
        KillTimer(bar,saveTimer);
        if(!safe&&!exercise&&reviewAssets.empty()){ if(cfg.save()) dirtyConfig=false; else log(L"Settings save failed"); }
        break;
    case frameTimer:if(wallpaper)wallpaper->render();break;
    case searchTimer:{
        KillTimer(bar,searchTimer);
        if(!tool||!find)break;
        if(toolType!=Tool::settings){fillResults();break;}
        auto query=windowText(find);
        if(query.empty())break;
        for(size_t i=0;i<pages.size();++i)if(std::wstring_view(pages[i]).find(query)!=std::wstring_view::npos){
            page=static_cast<int>(i);buildTool();break;
        }
        break;
    }
    case exerciseTimer:
        ++scenarioStep;
        if(scenarioStep==1){setPanel(Panel::wallpaper);log(L"Exercise selected wallpaper");}
        if(scenarioStep==2){setPanel(Panel::control);log(L"Exercise interrupted capsule expansion");}
        if(scenarioStep==3)setPanel(Panel::closed);
        if(scenarioStep==5){setPanel(Panel::monitor);log(L"Exercise selected live metrics");}
        if(scenarioStep==10){setPanel(Panel::closed);KillTimer(bar,exerciseTimer);}
        break;
    }
}
void App::init() {
    auto popup=(inspection?WS_EX_APPWINDOW:WS_EX_TOOLWINDOW)|WS_EX_TOPMOST|WS_EX_NOACTIVATE;
    bar=window(barClass,L"DesktopExtension トップバー",WS_POPUP|WS_CLIPCHILDREN,popup);
    dropdown=window(dropdownClass,L"DesktopExtension 詳細",WS_POPUP|WS_CLIPCHILDREN,popup);
    dock=window(dockClass,L"DesktopExtension Dock",WS_POPUP|WS_CLIPCHILDREN,popup);
    reservedWindow=window(reserveClass,L"DesktopExtension 作業領域",WS_POPUP,WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE);
    if(!bar||!dropdown||!dock||!reservedWindow){log(L"Required window creation failed");PostQuitMessage(2);return;}
    async=std::make_shared<AsyncSurface>();async->owner=bar;
    thumbs=std::make_unique<Thumbnails>(bar);
    refreshAdditionalClocks();
    display();
    clock=clockText();
    for(size_t i=0;i<modules.size();++i)barItems[i].button=button(bar,modules[i],static_cast<int>(i)+1,0,0,0);
    createTrayButtons();
    syncTrayApps();
    material();
    measureBar();
    ShowWindow(bar,SW_SHOWNOACTIVATE);
    // display() measured the bar before its child buttons were created.
    layoutBar();
    // layoutBar() skips the backing when the hidden measure already set this geometry.
    syncSurface(bar);
    UpdateWindow(bar);
    tracker.start(bar);
    refreshWindows();
    if(dockShown)UpdateWindow(dock);
    log(L"Bar and Dock input ready after "+std::to_wstring(ticks()-started)+L" ms");
    taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    explorer=shellFingerprint();
    if(!RegisterHotKey(bar,1,MOD_CONTROL|MOD_ALT|MOD_SHIFT|MOD_NOREPEAT,VK_F12))log(L"Recovery hotkey unavailable; use command or settings");
    if(!RegisterHotKey(bar,2,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_SPACE))log(L"Launcher hotkey unavailable; use bar");
    WTSRegisterSessionNotification(bar,NOTIFY_FOR_THIS_SESSION);
    displayNotice=RegisterPowerSettingNotification(bar,&GUID_SESSION_DISPLAY_STATUS,DEVICE_NOTIFY_WINDOW_HANDLE);
    if(cfg.hideTaskbar)taskbar(true);
    wallpaper=std::make_unique<Wallpaper>(bar);
    if(!safe){
        if(cfg.wallAccent)refreshWallpaperTint();
        if(!testVideo.empty())startVideo(testVideo);
        else if(!cfg.video.empty())startVideo(cfg.video);
        services=std::make_unique<Services>(bar);
        services->persistHistory(cfg.persistNotices);
        services->start(cfg.notificationAccess||notificationProbe);
        snapshot=services->snapshot();
        weather=std::make_unique<Weather>(bar);
        if(cfg.weatherBar||cfg.weatherWidget)weather->update(cfg.city);
    }
    SetTimer(bar,tickTimer,1000,nullptr);
    if(exercise)SetTimer(bar,exerciseTimer,150,nullptr);
    indexApps();
    if(showSettings)showTool(Tool::settings);
    if(!initialRoute.empty())openRoute(routeNumber(initialRoute));
    initialized=true;
    if(closeRequested)PostMessageW(bar,WM_CLOSE,0,0);
}
void App::saveDirtyConfig() {
    if(safe||exercise||!reviewAssets.empty()||!dirtyConfig)return;
    if(cfg.save())dirtyConfig=false; else log(L"Settings save failed");
}
void App::shutdown() {
    if(exiting)return;
    exiting=true;
    logCapsuleTrace(capsuleTrace.get(),L"bar",L"shutdown");
    logCapsuleTrace(dropdownTrace.get(),L"dropdown",L"shutdown");
    trayApps.stop();
    hoverTray(nullptr);
    trayTip.surface.reset();
    if(trayTip.window){DestroyWindow(trayTip.window);trayTip.window=nullptr;}
    indexWorker.request_stop();
    if(async){std::lock_guard lock(async->mutex);async->owner=nullptr;}
    KillTimer(bar,frameTimer);
    if(displayNotice)UnregisterPowerSettingNotification(displayNotice);
    WTSUnRegisterSessionNotification(bar);
    UnregisterHotKey(bar,1);UnregisterHotKey(bar,2);
    services.reset();weather.reset();thumbs.reset();widgets.clear();wallpaper.reset();
    weatherArt.reset();weatherChart.reset();
    if(weatherTemperatureFont){DeleteObject(weatherTemperatureFont);weatherTemperatureFont=nullptr;}
    spectrum.setEnabled(false);
    art.reset();artStream.Reset();
    // These COM references must not outlive the apartment. describeWeather() first clears the annotation.
    audio.clear();
    if(weatherAccessibility){panel=Panel::closed;describeWeather();weatherAccessibility.Reset();}
    tracker.stop();closePreview();
    unreserve();restoreTaskbar();
    recovery.stop();
    dockTip.surface.reset();
    if(dockTip.window){DestroyWindow(dockTip.window);dockTip.window=nullptr;}
    barSurface.reset();dropdownSurface.reset();dockSurface.reset();toolSurface.reset();
    KillTimer(bar,saveTimer);
    saveDirtyConfig();
    if(tool)DestroyWindow(tool);
    if(dropdown)DestroyWindow(dropdown);
    if(preview)DestroyWindow(preview); // Also destroys the owned thumbnail window.
    if(dock)DestroyWindow(dock);
    if(reservedWindow)DestroyWindow(reservedWindow);
    if(indexWorker.joinable())indexWorker.join();
    index.images.clear();
    if(baseBrush)DeleteObject(baseBrush);
    if(cardBrush)DeleteObject(cardBrush);
    if(clearBrush)DeleteObject(clearBrush);
    for(auto handle:{font,bold,heading,smallFont,hero,mono}) if(handle)DeleteObject(handle);
    for(auto& [name,handle]:icons)if(handle)DestroyIcon(handle);
    dockImages.clear();
    ui::releaseResources();
}
App::~App() {
    // A normal exit has already shut down. After an error this releases what init() acquired while App is
    // still whole, so that no window can reach a destroyed App when the apartment is torn down.
    if(bar){
        try{shutdown();}catch(...){log(L"Shutdown after an error failed");}
        if(IsWindow(bar))DestroyWindow(bar);
    }
    if(paintReady)BufferedPaintUnInit();
    if(frameClock)CloseHandle(frameClock);
}
LRESULT CALLBACK App::callback(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(msg==WM_NCCREATE){
        auto ptr=reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams;
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(ptr));
    }
    auto self=reinterpret_cast<App*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    return self?self->handle(hwnd,msg,w,l):DefWindowProcW(hwnd,msg,w,l);
}
LRESULT App::handle(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(hwnd==settingsBody.window)return settingsPaneMessage(settingsBody,msg,w,l);
    if(hwnd==settingsNav.window)return settingsPaneMessage(settingsNav,msg,w,l);
    if(taskbarCreated&&msg==taskbarCreated){if(hwnd==bar)reconnect();return 0;}
    switch(msg){
    case WM_NCCREATE:{
        // Mark the development bar now: FindWindowW cannot return it yet, so a waiting --exit never sees it
        // unmarked. bar is not assigned until CreateWindowExW returns, so identify it by class.
        wchar_t cls[64]{};
        if(dataProfile()==DataProfile::development&&GetClassNameW(hwnd,cls,64)&&std::wstring_view(cls)==barClass&&
            !SetPropW(hwnd,developmentBarProperty,reinterpret_cast<HANDLE>(1))){
            log(L"Development profile window identification failed");return FALSE; // CreateWindowExW then fails.
        }
        break;
    }
    case WM_NCCALCSIZE:case WM_NCPAINT:
        if(hwnd==tool&&toolType==Tool::settings)return 0;
        break;
    case WM_NCACTIVATE:
        if(hwnd==tool&&toolType==Tool::settings)return DefWindowProcW(hwnd,msg,w,-1);
        break;
    case WM_GETMINMAXINFO:
        if(hwnd==tool&&toolType==Tool::settings){
            auto limits=reinterpret_cast<MINMAXINFO*>(l);
            limits->ptMinTrackSize={std::min(p(610),width(screen.rcWork)),std::min(p(398),height(screen.rcWork))};
            return 0;
        }
        break;
    case WM_SIZE:
        if(hwnd==tool&&toolType==Tool::settings&&w!=SIZE_MINIMIZED){
            const int unit=std::max(1,p(96));
            settingsSize={MulDiv(LOWORD(l),96,unit),MulDiv(HIWORD(l),96,unit)};
            endToolFade(); // The image no longer matches the window's size.
            crop(tool,LOWORD(l),HIWORD(l),p(23));
            layoutSettings();
            return 0;
        }
        break;
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT drawing{};HDC dc=BeginPaint(hwnd,&drawing);RECT rect{};GetClientRect(hwnd,&rect);
        if(hwnd==bar||hwnd==dropdown){
            auto* trace=hwnd==bar?capsuleTrace.get():dropdownTrace.get();
            auto* sample=trace?trace->currentFrame():nullptr;
            const auto before=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
            if(hwnd==bar)drawBar(dc,rect);
            else bufferedPaint(dc,drawing.rcPaint,[&](HDC output){drawDropdown(output,rect);});
            if(sample)sample->paintMs+=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-before);
        }
        if(hwnd==dock)drawDock(dc,rect);
        if(hwnd==tool)bufferedPaint(dc,drawing.rcPaint,[&](HDC output){drawTool(output,rect);});
        if(hwnd==dockTip.window||hwnd==trayTip.window)bufferedPaint(dc,drawing.rcPaint,[&](HDC output){
            const auto& tip=hwnd==trayTip.window?trayTip:dockTip;
            ui::fill(output,rect,tip.glass?paintKey:materialFor(true).tone);
            const int bottom=tip.lines[1].empty()?rect.bottom:p(tooltipHeight);
            for(size_t i=0;i<tip.lines.size();++i){
                if(tip.lines[i].empty())continue;
                const int offset=i==0?0:p(19);
                ui::label(output,tip.lines[i],{p(12),offset,rect.right-p(12),bottom+offset},smallFont,palette().text,
                    DT_VCENTER|DT_CENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
            }
        });
        if(hwnd==previewImage)ui::fill(dc,rect,materialFor(true).tone);
        if(hwnd==preview){
            const auto material=materialFor(true);
            ui::fill(dc,rect,material.tone);
            ui::card(dc,rect,p(11),CLR_INVALID,palette().line);
        }
        EndPaint(hwnd,&drawing);return 0;
    }
    case WM_MEASUREITEM:
        if(l) {
            auto item=reinterpret_cast<MEASUREITEMSTRUCT*>(l);
            if(item->CtlType==ODT_LISTBOX){item->itemHeight=p(listItemHeight(static_cast<int>(item->CtlID)));return TRUE;}
            if(item->CtlType==ODT_MENU&&hwnd==dock&&item->itemData){
                const auto title=reinterpret_cast<const wchar_t*>(item->itemData);
                item->itemWidth=std::clamp(ui::textWidth(title,font)+p(30),p(130),p(330));
                item->itemHeight=p(33);return TRUE;
            }
        }
        break;
    case WM_DRAWITEM:
        if(l){
            const auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
            if(item.CtlType==ODT_MENU){
                if(hwnd!=dock||!item.itemData)break;
                const auto& c=palette();
                auto area=item.rcItem;
                ui::fill(item.hDC,area,c.card);
                InflateRect(&area,-p(3),-p(2));
                if(item.itemState&ODS_SELECTED)ui::card(item.hDC,area,p(6),c.hover);
                area.left+=p(11);area.right-=p(8);
                surfaceText(item.hDC,reinterpret_cast<const wchar_t*>(item.itemData),area,font,c.text);
            }else if(item.CtlType==ODT_LISTBOX){
                drawList(item,hwnd);
            }else{
                auto* trace=hwnd==bar?capsuleTrace.get():hwnd==dropdown?dropdownTrace.get():nullptr;
                auto* sample=trace?trace->currentFrame():nullptr;
                const auto before=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
                bufferedPaint(item.hDC,item.rcItem,[&](HDC output){
                    auto frame=item;
                    frame.hDC=output;
                    if(hwnd==tool&&toolType==Tool::apps&&item.CtlID>=gridItemId&&item.CtlID<gridItemId+gridMaxItems)
                        drawGridItem(frame);
                    else drawButton(frame,hwnd);
                });
                if(sample)sample->paintMs+=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-before);
            }
            return TRUE;
        }
        break;
    case WM_CTLCOLORBTN:case WM_CTLCOLORSTATIC:case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{
        auto dc=reinterpret_cast<HDC>(w);
        const bool settingsEdit=hwnd==tool&&toolType==Tool::settings&&msg==WM_CTLCOLOREDIT;
        const bool field=(msg==WM_CTLCOLOREDIT&&!settingsEdit)||msg==WM_CTLCOLORLISTBOX;
        SetTextColor(dc,palette().text);
        if((hwnd==bar&&barGlass)||(hwnd==dropdown&&dropdownGlass)||(hwnd==dock&&dockGlass)){
            SetBkColor(dc,paintKey);
            return reinterpret_cast<LRESULT>(clearBrush);
        }
        SetBkColor(dc,field?palette().card:palette().base);
        return reinterpret_cast<LRESULT>(field?cardBrush:baseBrush);
    }
    case WM_ACTIVATE:
        if(hwnd==tool&&toolType==Tool::apps&&LOWORD(w)==WA_INACTIVE&&reinterpret_cast<HWND>(l)!=dock)
            PostMessageW(hwnd,dismissApps,0,0);
        break;
    case WM_ACTIVATEAPP:
        if(hwnd==tool&&toolType==Tool::apps&&!w)PostMessageW(hwnd,dismissApps,0,0);
        break;
    case toolFadeReady:
        if(hwnd==bar){startToolFade();return 0;}
        break;
    case dismissApps:
        if(hwnd==tool&&toolType==Tool::apps&&GetForegroundWindow()!=tool)closeTool();
        return 0;
    case WM_LBUTTONDOWN:
        if(hwnd==tool&&toolType==Tool::settings&&focusSettingsEditAt(hwnd,{GET_X_LPARAM(l),GET_Y_LPARAM(l)}))
            return 0;
        if(hwnd==tool&&toolType==Tool::apps){
            RECT area{};GetClientRect(tool,&area);
            const RECT field{p(gridInset),p(gridSearchTop),area.right-p(gridInset),p(gridSearchTop)+p(46)};
            if(PtInRect(&field,{GET_X_LPARAM(l),GET_Y_LPARAM(l)})){SetFocus(find);return 0;}
        }
        break;
    case WM_MOUSEACTIVATE:
        if(hwnd==preview||hwnd==previewImage||hwnd==dock||hwnd==bar||hwnd==dropdown)return MA_NOACTIVATE;
        break;
    case WM_MOUSEMOVE:
        if(hwnd==dock){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&tracking);
            updateDockHover();
            return 0;
        }
        break;
    case WM_MOUSELEAVE:
        if(hwnd==dock){updateDockHover();return 0;}
        break;
    case WM_NCHITTEST:
        if(hwnd==preview||hwnd==previewImage||hwnd==dockTip.window||hwnd==trayTip.window)return HTTRANSPARENT;
        if(hwnd==tool){
            POINT position{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(hwnd,&position);
            if(position.y>=0&&position.y<p(45)&&ChildWindowFromPointEx(hwnd,position,CWP_SKIPINVISIBLE)==hwnd)return HTCAPTION;
        }
        break;
    case WM_CONTEXTMENU:
        if(trayContextMenu(hwnd,reinterpret_cast<HWND>(w),l))return 0;
        if(hwnd==bar||hwnd==dropdown||hwnd==dock){
            if(hwnd!=dock){
                const auto menu=CreatePopupMenu();
                AppendMenuW(menu,MF_STRING,1,L"設定");
                AppendMenuW(menu,MF_STRING,2,L"標準タスクバーを一時表示");
                AppendMenuW(menu,MF_STRING,3,L"終了");
                // An open panel owns its menu and so keeps keyboard focus. The notification popup takes no focus
                // and may time out under the menu, so the bar owns that one.
                const auto owner=hwnd==dropdown&&panel!=Panel::fresh?dropdown:bar;
                POINT cursor{};GetCursorPos(&cursor);SetForegroundWindow(owner);
                UINT choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,cursor.x,cursor.y,0,owner,nullptr);
                DestroyMenu(menu);
                if(choice==1)showTool(Tool::settings);
                if(choice==2)taskbar(false,true);
                if(choice==3)PostMessageW(bar,WM_CLOSE,0,0);
            }else contextDock(std::max(0,GetDlgCtrlID(reinterpret_cast<HWND>(w))-dockId));
            return 0;
        }
        break;
    case WM_MOUSEWHEEL:case WM_MOUSEHWHEEL:
        if(hwnd==dropdown&&weatherWheel(msg,w,l))return 0;
        break;
    case WM_COMMAND:{
        int id=LOWORD(w),event=HIWORD(w);
        if(hwnd==tool&&toolType==Tool::settings&&(event==EN_SETFOCUS||event==EN_KILLFOCUS)&&l){
            const auto edit=reinterpret_cast<HWND>(l);
            const auto frame=settingsEditFrame(edit);
            InvalidateRect(GetParent(edit),&frame,FALSE);
            if(edit==find)InvalidateRect(edit,nullptr,FALSE);
        }
        if(hwnd==bar&&id>0&&id<=9){if(event==BN_CLICKED)mainCommand(id);return 0;}
        if(hwnd==bar&&id>=trayButtonBase&&id<=trayButtonBase+trayIconSlots){
            if(event==BN_CLICKED)trayBarCommand(id-trayButtonBase);
            return 0;
        }
        if(hwnd==dropdown&&id>=detail&&id<detail+80){
            if((id<detail+40&&buttonPressed(event))||id>=detail+40)panelCommand(id-detail,event);
            return 0;
        }
        if(hwnd==dock&&id>=dockId){if(event==BN_CLICKED)selectDock(id-dockId);return 0;}
        if(hwnd==tool&&toolType==Tool::apps){
            if(id>=gridItemId&&id<gridItemId+gridMaxItems){
                if(event==BN_CLICKED)openGridItem(static_cast<size_t>(id-gridItemId));
                return 0;
            }
            if(id==setting+90&&(event==EN_SETFOCUS||event==EN_KILLFOCUS)){
                RECT area{};GetClientRect(hwnd,&area);
                const RECT field{p(gridInset),p(gridSearchTop),area.right-p(gridInset),p(gridSearchTop)+p(46)};
                InvalidateRect(hwnd,&field,FALSE);
            }
        }
        if(hwnd==tool&&toolType==Tool::settings&&id>=nav&&id<nav+static_cast<int>(pages.size())){
            // Rebuilding the controls also sends button focus notifications.
            if(event==BN_CLICKED){
                page=id-nav;
                buildTool();
            }
            return 0;
        }
        if(hwnd==tool&&id>=setting){settingsCommand(id-setting,event);return 0;}
        break;
    }
    case WM_NOTIFY:
        if(hwnd==tool&&toolType==Tool::settings&&page==4&&l&&reinterpret_cast<NMHDR*>(l)->hwndFrom==toolList&&
            (reinterpret_cast<NMHDR*>(l)->code==NM_DBLCLK||reinterpret_cast<NMHDR*>(l)->code==NM_RETURN)){
            auto selectedItem=ListView_GetNextItem(toolList,-1,LVNI_SELECTED);
            if(selectedItem>=0&&static_cast<size_t>(selectedItem)<galleryDisplayed.size())applyWallpaper(std::wstring(galleryDisplayed[selectedItem]),tool);
            return 0;
        }
        break;
    case slideFinished:if(hwnd==bar)audioChanged(reinterpret_cast<HWND>(l));return 0;
    case radiosReady:
        {
        const bool wasEthernet=radio.usesEthernet();
        if(async){std::lock_guard lock(async->mutex);radio=async->radio;}
        const bool networkChanged=wasEthernet!=radio.usesEthernet();
        if(panel==Panel::control){
            if(controlPage==ControlPage::overview){
                if(networkChanged)SetDlgItemTextW(dropdown,detail+10,radio.networkName());
                const bool hasBrightness=GetDlgItem(dropdown,detail+33)!=nullptr;
                refreshRadioPanel=hasBrightness!=(radio.brightness>=0);
                if(refreshRadioPanel&&!dropdownMotion.started&&!GetCapture()){
                    refreshRadioPanel=false;
                    panelWidgets();
                    layoutDropdown();
                }
                for(auto ctrl:panelChildren)InvalidateRect(ctrl,nullptr,FALSE);
            }else if(controlPage==ControlPage::network&&networkChanged){
                SetDlgItemTextW(dropdown,detail+19,networkSettingsLabel());
            }
            InvalidateRect(dropdown,nullptr,FALSE);
        }
        return 0;
        }
    case WM_THUMBNAILS:
        if(cfg.wallAccent)refreshWallpaperTint();
        if(panel==Panel::wallpaper&&list)InvalidateRect(list,nullptr,FALSE);
        if(tool&&toolType==Tool::settings&&page==4)refreshGalleryIcons();
        return 0;
    case trayAppsReady:
        if(hwnd==bar&&trayStarted){
            if(w==1)showSystemTray();
            else updateTrayApps();
        }
        return 0;
    case filesReady:
        if(tool&&toolType==Tool::search)fillResults();
        return 0;
    case WM_HSCROLL:
        if(hwnd==tool&&l){
            auto control=reinterpret_cast<HWND>(l);
            const int id=GetDlgCtrlID(control)-setting;
            if(id>=60&&id<=62){
                const int value=static_cast<int>(SendMessageW(control,TBM_GETPOS,0,0));
                const auto text=std::to_wstring(value)+(id==62?L"%":L" DIP");
                SetDlgItemTextW(settingsBody.window,setting+id+10,text.c_str());
                if(LOWORD(w)!=TB_THUMBTRACK){
                    if(id==60)cfg.corner=value;
                    if(id==61)cfg.spacing=value;
                    if(id==62)cfg.surfaceOpacity=value;
                    dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);
                    // layoutBar() and layoutDropdown() skip the backing when the geometry is unchanged,
                    // as for an opacity or corner change.
                    measureBar();layoutBar();syncSurface(bar);layoutDropdown();syncSurface(dropdown);layoutDock();
                }
                return 0;
            }
        }
        if(hwnd==dropdown&&l){
            auto ctrl=reinterpret_cast<HWND>(l);
            const int id=GetDlgCtrlID(ctrl);
            const auto code=LOWORD(w);
            if(panel==Panel::media&&ctrl==slider){
                if(GetCapture()!=slider&&seekRequested(code))commitMediaSeek();
            }else if(code==TB_ENDTRACK||code==TB_THUMBPOSITION){
                if(id==detail+31||id==detail+32||id==detail+33)audioChanged(ctrl);
            }
            if(code==TB_THUMBTRACK&&(id==detail+31||id==detail+33))InvalidateRect(dropdown,nullptr,FALSE);
            return 0;
        }
        break;
    case WM_TIMER:if(hwnd==bar)timer(w);return 0;
    case WM_WINDOWPOSCHANGED:
        if(hwnd==tool&&tool&&!toolClosing)syncSurface(tool);
        break;
    case WM_HOTKEY:if(w==1)taskbar(false,true);else if(w==2)showTool(Tool::search);return 0;
    case ui::WM_SURFACE_HOVER: {
        if(hwnd==dock){updateDockHover();return 0;}
        if(hwnd==bar){hoverTray(reinterpret_cast<HWND>(w));return 0;}
        if(hwnd!=dropdown)return 0;
        auto next=reinterpret_cast<HWND>(w);
        if(!next||GetParent(next)!=dropdown||!tracksButtonHover(next))next=nullptr;
        if(next!=dropdownHover){
            if(dropdownHover&&IsWindow(dropdownHover)){
                RemovePropW(dropdownHover,buttonHover);InvalidateRect(dropdownHover,nullptr,FALSE);
            }
            dropdownHover=next;
            if(next){
                SetPropW(next,buttonHover,reinterpret_cast<HANDLE>(1));
                InvalidateRect(next,nullptr,FALSE);
            }
        }
        return 0;
    }
    case WM_TRACK:
        if(!exiting){SetTimer(bar,refreshTimer,100,nullptr);policy();}
        return 0;
    case WM_SERVICE:if(!exiting)serviceChanged(w);return 0;
    case WM_VIDEO:
        if(!exiting&&wallpaper&&wallpaper->matches(reinterpret_cast<HWND>(w))){
            wallpaper->event(LOWORD(l),0);status=wallpaper->status();policy();
            if(!wallpaper->active())KillTimer(bar,frameTimer);
            if(panel==Panel::wallpaper)InvalidateRect(dropdown,nullptr,FALSE);
        }
        return 0;
    case WM_DISPLAYCHANGE:case WM_DPICHANGED:
        if(hwnd==bar&&!exiting){display();refreshWindows();if(trayStarted)trayApps.refresh();}
        return 0;
    case WM_SETTINGCHANGE:case WM_THEMECHANGED:
        if(hwnd==bar&&!exiting&&msg==WM_SETTINGCHANGE)updateCalendarClocks();
        if(hwnd==bar&&!exiting){material();reserve();layoutDock();}
        return 0;
    case WM_WTSSESSION_CHANGE:
        if(w==WTS_SESSION_LOCK)locked=true;
        if(w==WTS_SESSION_UNLOCK){locked=false;if(trayStarted)trayApps.refresh();}
        policy();return 0;
    case WM_POWERBROADCAST:
        if(w==PBT_APMSUSPEND)sleeping=true;
        if(w==PBT_APMRESUMEAUTOMATIC||w==PBT_APMRESUMESUSPEND){sleeping=false;reconnect();}
        if(w==PBT_POWERSETTINGCHANGE&&l){
            auto data=reinterpret_cast<POWERBROADCAST_SETTING*>(l);
            if(IsEqualGUID(data->PowerSetting,GUID_SESSION_DISPLAY_STATUS)&&data->DataLength>=sizeof(DWORD))
                screenOff=*reinterpret_cast<const DWORD*>(data->Data)==PowerMonitorOff;
        }
        policy();return TRUE;
    case appbarMessage:if(hwnd==reservedWindow&&w==ABN_POSCHANGED)reserve();return 0;
    case appsReady:if(tool&&toolType!=Tool::settings)fillResults();return 0;
    case gridImagesReady:
        {
            std::lock_guard lock(index.mutex);
            index.imagesPosted=false;
        }
        if(tool&&toolType==Tool::apps)
            for(size_t at=0;at<results.size();++at)InvalidateRect(gridButtons[at],nullptr,FALSE);
        return 0;
    case restoreMessage:if(hwnd==bar)taskbar(false);return 0;
    case openSurface:if(hwnd==bar&&w>=1&&w<=routes.size())openRoute(static_cast<unsigned>(w));return 0;
    case WM_QUERYENDSESSION:
        if(hwnd==bar){
            const bool wasHidden=shellHidden;
            querySessionEnd(shellHidden,sessionRehide,[]{return restoreTaskbar();});
            if(wasHidden)layoutDock();
        }
        return TRUE;
    case WM_ENDSESSION:
        if(hwnd!=bar)return 0;
        if(w)saveDirtyConfig(); // The process ends without shutdown().
        else cancelSessionEnd(shellHidden,sessionRehide,temporaryTray,[]{return restoreTaskbar();},[this]{taskbar(true);});
        return 0;
    case WM_CLOSE:
        if(hwnd==bar){
            if(!initialized){closeRequested=true;return 0;} // init() posts it again when everything exists.
            shutdown();DestroyWindow(hwnd);PostQuitMessage(0);return 0;
        }
        if(hwnd==dropdown){setPanel(Panel::closed);return 0;}
        if(hwnd==tool){closeTool();return 0;}
        return 0; // Alt+F4 must not destroy the Dock or an auxiliary window; teardown uses DestroyWindow.
    case WM_DESTROY:
        if(hwnd==tool){
            endToolFade();
            toolSurface.hide();toolSurface.reset();
            tool=nullptr;toolChildren.clear();find=nullptr;toolList=nullptr;
            settingsBody={};settingsNav={};settingsRows.clear();settingsLinks.clear();settingsBuiltPage=-1;
            gridButtons.clear();gridMatches.clear();gridFolders.clear();results.clear();
            galleryButtons.clear();
            KillTimer(bar,toolTimer);KillTimer(bar,searchTimer);toolStart=0;toolClosing=false;
            if(async){
                std::lock_guard lock(async->mutex);
                ++async->generation;
                async->exactFiles.pendingQuery.clear();
                async->substringFiles.pendingQuery.clear();
            }
        }
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
int App::run() {
    for(const auto cls:{barClass,dropdownClass,dockClass,panelClass,reserveClass,previewClass,tipClass,settingsPaneClass}){
        WNDCLASSW c{};c.hInstance=instance();c.lpszClassName=cls;c.lpfnWndProc=callback;
        c.hCursor=LoadCursorW(nullptr,IDC_ARROW);c.hIcon=LoadIconW(instance(),MAKEINTRESOURCEW(101));
        if(!RegisterClassW(&c))return 2;
    }
    frameClock=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_MODIFY_STATE|SYNCHRONIZE);
    if(!frameClock)frameClock=CreateWaitableTimerW(nullptr,FALSE,nullptr);
    paintReady=SUCCEEDED(BufferedPaintInit());
    LARGE_INTEGER frequency{};
    if(QueryPerformanceFrequency(&frequency))motionFrequency=frequency.QuadPart;
    if(traceCapsule){
        capsuleTrace=std::make_unique<ui::CapsuleTrace>();
        dropdownTrace=std::make_unique<ui::CapsuleTrace>();
    }
    init();
    MSG msg{};
    for(;;){
        if(frameClock&&WaitForSingleObject(frameClock,0)==WAIT_OBJECT_0)animate();
        if(!PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
            const DWORD count=frameClock?1u:0u;
            const auto state=MsgWaitForMultipleObjectsEx(count,frameClock?&frameClock:nullptr,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            if(state==WAIT_FAILED)break;
            if(count&&state==WAIT_OBJECT_0)animate();
            continue;
        }
        if(msg.message==WM_QUIT)break;
        if(msg.message==WM_LBUTTONDOWN&&toolType==Tool::search&&toolList&&msg.hwnd==toolList){
            const auto item=SendMessageW(toolList,LB_ITEMFROMPOINT,0,msg.lParam);
            RECT bounds{};
            if(!HIWORD(item)&&LOWORD(item)<results.size()&&
                SendMessageW(toolList,LB_GETITEMRECT,LOWORD(item),reinterpret_cast<LPARAM>(&bounds))!=LB_ERR&&
                PtInRect(&bounds,POINT{GET_X_LPARAM(msg.lParam),GET_Y_LPARAM(msg.lParam)}))
                searchSelectionExplicit=true;
        }
        if((msg.message==WM_MOUSEWHEEL||msg.message==WM_MOUSEHWHEEL)&&msg.hwnd!=dropdown&&
            weatherWheel(msg.message,msg.wParam,msg.lParam))continue;
        if(msg.message==WM_MOUSEWHEEL&&tool&&toolType==Tool::apps&&(msg.hwnd==tool||IsChild(tool,msg.hwnd))){
            POINT cursor{GET_X_LPARAM(msg.lParam),GET_Y_LPARAM(msg.lParam)};
            RECT area{};
            if(ScreenToClient(tool,&cursor)&&GetClientRect(tool,&area)&&PtInRect(&area,cursor)){
                gridWheelRemainder+=GET_WHEEL_DELTA_WPARAM(msg.wParam);
                const int steps=gridWheelRemainder/WHEEL_DELTA;
                gridWheelRemainder%=WHEEL_DELTA;
                if(steps)showGridPage(-steps);
                continue;
            }
        }
        if(msg.message==WM_KEYDOWN&&(msg.hwnd==bar||IsChild(bar,msg.hwnd)||msg.hwnd==dropdown||IsChild(dropdown,msg.hwnd)||
            tool&&(msg.hwnd==tool||IsChild(tool,msg.hwnd)))){
            const bool inTool=tool&&(msg.hwnd==tool||IsChild(tool,msg.hwnd));
            if(panel==Panel::weather&&(msg.hwnd==dropdown||IsChild(dropdown,msg.hwnd))&&
                (msg.wParam==VK_LEFT||msg.wParam==VK_RIGHT)){
                scrollWeatherHours(msg.wParam==VK_LEFT?-1:1);
                continue;
            }
            if(msg.wParam==VK_ESCAPE){
                if(inTool&&toolType==Tool::apps&&!gridFolders.empty())leaveGridFolder();
                else if(inTool)closeTool();
                else if(panel!=Panel::closed)setPanel(Panel::closed);
                continue;
            }
            if(inTool&&toolType==Tool::apps){
                const auto tile=std::find(gridButtons.begin(),gridButtons.end(),msg.hwnd);
                if(tile!=gridButtons.end()){
                    const auto at=static_cast<int>(tile-gridButtons.begin());
                    const auto step=msg.wParam==VK_UP?-gridColumns:msg.wParam==VK_DOWN?gridColumns:
                        msg.wParam==VK_LEFT?-1:msg.wParam==VK_RIGHT?1:0;
                    if(step){
                        const auto next=at+step;
                        if(next>=0&&static_cast<size_t>(next)<results.size())SetFocus(gridButtons[next]);
                        else if(msg.wParam==VK_UP)SetFocus(find);
                        continue;
                    }
                    if(msg.wParam==VK_RETURN){openGridItem(at);continue;}
                }else if(msg.hwnd==find&&(msg.wParam==VK_RETURN||msg.wParam==VK_DOWN)){
                    const auto ime=ImmGetContext(find);
                    const bool composing=ime&&ImmGetCompositionStringW(ime,GCS_COMPSTR,nullptr,0)>0;
                    if(ime)ImmReleaseContext(find,ime);
                    if(!composing&&!results.empty()){
                        if(msg.wParam==VK_RETURN)openGridItem(0);
                        else SetFocus(gridButtons.front());
                        continue;
                    }
                }
            }
            if(inTool&&toolType==Tool::search&&msg.hwnd==find&&toolList&&
                (msg.wParam==VK_DOWN||msg.wParam==VK_UP)){
                HIMC ime=ImmGetContext(find);
                const bool composition=ime&&ImmGetCompositionStringW(ime,GCS_COMPSTR,nullptr,0)>0;
                if(ime)ImmReleaseContext(find,ime);
                if(!composition){
                    flushSearch();
                    if(!results.empty()){
                        const auto at=SendMessageW(toolList,LB_GETCURSEL,0,0);
                        const auto next=std::clamp(at+(msg.wParam==VK_DOWN?1:-1),0LL,static_cast<long long>(results.size())-1);
                        searchSelectionExplicit=true;
                        SendMessageW(toolList,LB_SETCURSEL,next,0);
                    }
                    continue;
                }
            }
            if(inTool&&toolType==Tool::search&&(msg.hwnd==find||msg.hwnd==toolList)&&msg.wParam==VK_RETURN) {
                HIMC context=ImmGetContext(find);
                const bool composing=context&&ImmGetCompositionStringW(context,GCS_COMPSTR,nullptr,0)>0;
                if(context)ImmReleaseContext(find,context);
                if(!composing){flushSearch();openResult();continue;}
            }
        }
        if(tool&&(msg.hwnd==tool||IsChild(tool,msg.hwnd))){
            const auto previousFocus=toolType==Tool::settings?GetFocus():nullptr;
            if(IsDialogMessageW(tool,&msg)){
                // Dialog processing also dispatches mouse messages. Only reveal newly focused controls.
                if(toolType==Tool::settings){
                    const auto focused=GetFocus();
                    if(focused!=previousFocus)ensureSettingVisible(focused);
                }
                continue;
            }
        }
        if(msg.hwnd!=bar&&IsChild(bar,msg.hwnd)&&IsDialogMessageW(bar,&msg))continue;
        if(msg.hwnd!=dropdown&&IsChild(dropdown,msg.hwnd)&&IsDialogMessageW(dropdown,&msg))continue;
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
    shutdown();
    return static_cast<int>(msg.wParam);
}
namespace {
struct StartupPlatform {
    static void stopGraphics(ULONG_PTR token){Gdiplus::GdiplusShutdown(token);}
    static void closeHandle(HANDLE handle){CloseHandle(handle);}
    static void leaveApartment(){winrt::uninit_apartment();}
};
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    using namespace dx;
    int argc{};
    auto argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    std::vector<std::wstring> args;
    for(int i=1;i<argc;++i)args.emplace_back(argv[i]);
    if(argv)LocalFree(argv);
    const auto profile=takeDataProfile(args);
    if(!profile)return 2;
    setDataProfile(*profile);
    const auto matchesProfile=[&](HWND window){
        return (GetPropW(window,developmentBarProperty)!=nullptr)==(*profile==DataProfile::development);
    };
    if(args.size()==3&&args[0]==L"--guard"){
        try{return runGuard(std::stoul(args[1]),std::stoull(args[2]));}catch(...){return 2;}
    }
    if(args.size()==1&&args[0]==L"--restore-windows"){
        auto existing=FindWindowW(barClass,nullptr);
        if(existing)PostMessageW(existing,restoreMessage,0,0);
        return restoreTaskbar(true,10000)?0:3;
    }
    if(args.size()==2&&args[0]==L"--open"){
        auto existing=FindWindowW(barClass,nullptr);
        const auto route=routeNumber(args[1]);
        if(!route)return 2;
        if(existing&&!matchesProfile(existing))return 4;
        if(existing)return PostMessageW(existing,openSurface,route,0)?0:3;
    }
    if(args.size()==1&&args[0]==L"--exit"){
        const int result=requestExit(barClass,instanceMutex,matchesProfile,10000);
        if(result==3)log(L"Exit request was not confirmed");
        return result;
    }
    // Outside the try block: App is destroyed first, then GDI+, the single-instance mutex and the apartment,
    // and a caught WinRT error is released while its apartment still exists.
    StartupResources<StartupPlatform> startup;
    try{
        winrt::init_apartment(winrt::apartment_type::single_threaded);startup.apartment=true;
        if(args.size()==1&&args[0]==L"--diagnose-notifications"){
            winrt::uninit_apartment();startup.apartment=false;
            winrt::init_apartment();startup.apartment=true;
            return Services::probeNotifications();
        }
        if(args.size()==1&&args[0]==L"--diagnose"){
            DesktopHost::inspect();log(taskbarVisible()?L"Taskbar visible":L"Taskbar hidden");
            float volume{};bool mute{};
            log(L"Core Audio read "+errorHex(defaultVolume(volume,mute)));
            return 0;
        }
        startup.single=CreateMutexW(nullptr,TRUE,instanceMutex);
        if(!startup.single||GetLastError()==ERROR_ALREADY_EXISTS)return 4;
        if(!restoreTaskbar(false,10000)){log(L"Recovery journal unavailable; startup halted");return 3;}
        INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_BAR_CLASSES|ICC_LISTVIEW_CLASSES};
        InitCommonControlsEx(&controls);
        Gdiplus::GdiplusStartupInput gdiplus{};
        Gdiplus::GdiplusStartup(&startup.graphics,&gdiplus,nullptr);
        App app;
        for(size_t i=0;i<args.size();++i){
            if(args[i]==L"--safe-mode")app.safe=true;
            else if(args[i]==L"--keep-taskbar")app.noTaskbar=true;
            else if(args[i]==L"--settings")app.showSettings=true;
            else if(args[i]==L"--open"&&i+1<args.size())app.initialRoute=args[++i];
            else if(args[i]==L"--review-assets"&&i+1<args.size())app.reviewAssets=args[++i];
            else if(args[i]==L"--inspect-surfaces")app.inspection=true;
            else if(args[i]==L"--soft-material")app.softMaterial=true;
            else if(args[i]==L"--test-notification-connection")app.notificationProbe=true;
            else if(args[i]==L"--weather"&&i+1<args.size())app.testCity=args[++i];
            else if(args[i]==L"--exercise-capsule")app.exercise=true;
            else if(args[i]==L"--trace-capsule")app.traceCapsule=true;
            else if(args[i]==L"--video"&&i+1<args.size())app.testVideo=args[++i];
            else if(args[i]==L"--game-executable"&&i+1<args.size())app.gameRule=args[++i];
        }
        app.cfg=Config::load(app.safe);
        if(!app.reviewAssets.empty()){
            app.cfg.gallery.clear();app.cfg.video.clear();app.cfg.image.clear();
            app.cfg.notificationAccess=false;app.cfg.persistNotices=false;app.noTaskbar=true;
            std::error_code error;
            for(const auto& file:fs::directory_iterator(app.reviewAssets,error)){
                if(file.is_regular_file(error)&&!error&&(isVideo(file.path().wstring())||equal(file.path().extension().wstring(),L".png")))
                    app.cfg.gallery.push_back(file.path().wstring());
                if(app.cfg.gallery.size()==12)break;
            }
        }
        if(app.softMaterial)app.cfg.glass=false;
        if(!app.testCity.empty()){app.cfg.city=app.testCity;app.cfg.weatherBar=true;}
        return app.run();
    }catch(const winrt::hresult_error& error){log(L"Fatal startup error "+errorHex(error.code()));}
    catch(...){log(L"Fatal startup error");}
    restoreTaskbar();
    return 1;
}
