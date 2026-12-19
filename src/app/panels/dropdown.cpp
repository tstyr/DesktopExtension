#include "app/app.h"

namespace dx {
bool App::animationsEnabled() const {
    BOOL enabled=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0);
    return enabled&&!cfg.reduceMotion;
}

RECT App::placeDropdown(int w,int h) const {
    RECT barBounds{},anchor{};
    if(!GetWindowRect(bar,&barBounds))return {};
    if(panelModule){
        const auto& item=panelModule==trayModule?trayButtons.back():barItems[panelModule-1];
        if(IsWindowVisible(item.button))GetWindowRect(item.button,&anchor);
        else if(item.size){
            const auto start=barBounds.left+item.pos+(width(barBounds)-motion.targetWidth())/2;
            anchor={start,barBounds.top,start+item.size,barBounds.bottom};
        }
    }
    if(IsRectEmpty(&anchor))anchor=barBounds;
    const auto left=screen.rcWork.left+p(10);
    const auto right=screen.rcWork.right-p(10);
    if(w<=0||h<=0||right-left<w)return {};
    const auto x=std::clamp<LONG>(anchor.left+(width(anchor)-w)/2,left,right-w);
    const int y=barBounds.bottom+p(7);
    return {x,y,x+w,y+h};
}

void App::alignDropdown() {
    if(!IsWindowVisible(dropdown)||IsRectEmpty(&dropdownBounds))return;
    const auto next=placeDropdown(width(dropdownBounds),height(dropdownBounds));
    if(IsRectEmpty(&next)||EqualRect(&next,&dropdownBounds))return;
    dropdownBounds=next;
    const int y=next.top+static_cast<int>(std::lround(dropdownPose.offset*p(96)/96.0));
    SetWindowPos(dropdown,nullptr,next.left,y,0,0,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOSIZE|SWP_NOOWNERZORDER);
    syncSurface(dropdown);
}

void App::layoutDropdown() {
    if(!dropdown||panel==Panel::closed)return;
    SIZE size{};
    switch(panel){
    case Panel::media:size={406,227};break;
    case Panel::notice:size={466,378};break;
    case Panel::control:
        size={430,controlPage==ControlPage::overview?371-(GetDlgItem(dropdown,detail+33)?0:controlRowStep):340};
        break;
    case Panel::monitor:size={422,278};break;
    case Panel::calendar:{
        const int count=additionalClockCount();
        size={316,298+(count?12+count*25:0)};
        break;
    }
    case Panel::wallpaper:size={480,312};break;
    case Panel::weather:size={508,forecast.current.empty()?138:weatherPanelHeight};break;
    case Panel::fresh:size={328,94};break;
    case Panel::tray:
        size={330,100+34*std::clamp(traySnapshot?static_cast<int>(traySnapshot->items.size()):0,1,trayRows)};
        break;
    default:return;
    }
    RECT barBounds{};
    if(!GetWindowRect(bar,&barBounds))return;
    const int y=barBounds.bottom+p(7);
    const int w=std::min(p(size.cx),width(screen.rcWork)-p(10)*2);
    const int h=std::min(p(size.cy)-dropdownInset(),static_cast<int>(screen.rcWork.bottom)-y-p(8));
    if(w<=0||h<=0)return;
    dropdownBounds=placeDropdown(w,h);
    RECT intended=dropdownBounds,old{};
    OffsetRect(&intended,0,static_cast<int>(std::lround(dropdownPose.offset*p(96)/96.0)));
    GetWindowRect(dropdown,&old);
    if(!EqualRect(&old,&intended)){
        SetWindowPos(dropdown,HWND_TOPMOST,intended.left,intended.top,w,h,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
        syncSurface(dropdown);
    }
    if(panel==Panel::weather){
        const int footerTop=h-p(weatherFooterOffset);
        SetWindowPos(GetDlgItem(dropdown,detail+21),nullptr,p(weatherPanelInset),footerTop,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        SetWindowPos(GetDlgItem(dropdown,detail+20),nullptr,w-p(weatherPanelInset+106),footerTop,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        layoutWeatherHours({0,0,w,h});
        describeWeather();
    }
    if(panel==Panel::tray)layoutTrayPanel(w,h);
    const int radius=p(cfg.corner);
    if(width(old)!=w||height(old)!=h||dropdownRadius!=radius){
        ui::clipSurface(dropdown,w,h,radius);
        dropdownRadius=radius;
    }
    InvalidateRect(dropdown,nullptr,FALSE);
}

void App::presentDropdown(DropdownPose pose,ui::CapsuleFrameSample* sample) {
    if(!dropdown||IsRectEmpty(&dropdownBounds))return;
    const BYTE previous=dropdownAlpha();
    const bool visible=IsWindowVisible(dropdown)!=FALSE;
    const int oldOffset=static_cast<int>(std::lround(dropdownPose.offset*p(96)/96.0));
    dropdownPose=pose;
    const BYTE alpha=dropdownAlpha();
    if(!alpha){
        dropdownSurface.hide();
        ShowWindow(dropdown,SW_HIDE);
        return;
    }
    if((alpha==255)!=(previous==255)||!visible){
        const auto style=GetWindowLongPtrW(dropdown,GWL_EXSTYLE);
        SetWindowLongPtrW(dropdown,GWL_EXSTYLE,alpha==255?style&~WS_EX_TRANSPARENT:style|WS_EX_TRANSPARENT);
    }
    const int offset=static_cast<int>(std::lround(pose.offset*p(96)/96.0));
    if(visible&&previous==alpha&&oldOffset==offset)return;
    RECT bounds=dropdownBounds;
    OffsetRect(&bounds,0,offset);
    if(alpha!=previous||!visible)
        SetLayeredWindowAttributes(dropdown,paintKey,alpha,LWA_ALPHA|(dropdownGlass?LWA_COLORKEY:0));
    if(offset!=oldOffset||!visible)
        SetWindowPos(dropdown,nullptr,bounds.left,bounds.top,0,0,
            SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER|SWP_NOREDRAW);
    if(!visible){
        ShowWindow(dropdown,SW_SHOWNOACTIVATE);
        const auto before=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
        syncSurface(dropdown);
        if(sample)sample->surfaceMs=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-before);
        RedrawWindow(dropdown,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        if(panel!=Panel::fresh)SetForegroundWindow(dropdown);
    }else if(dropdownGlass){
        const auto before=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
        const bool presented=dropdownSurface.present(bounds,alpha);
        if(sample)sample->surfaceMs=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-before);
        if(!presented){
            dropdownGlass=false;
            dropdownSurface.hide();
            SetLayeredWindowAttributes(dropdown,0,alpha,LWA_ALPHA);
            RedrawWindow(dropdown,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        }
    }
}

void App::startDropdown(bool opening,bool changingTab) {
    const DropdownPose target{opening?1.0:0.0,opening||changingTab?0.0:-4.0};
    LARGE_INTEGER now{};
    const bool animate=!full&&motionFrequency&&animationsEnabled()&&QueryPerformanceCounter(&now);
    if(animate&&dropdownMotion.started&&dropdownMotion.to.opacity==target.opacity&&dropdownMotion.to.offset==target.offset)return;
    logCapsuleTrace(dropdownTrace.get(),L"dropdown",L"retargeted");
    if(!animate||dropdownPose.opacity==target.opacity){
        dropdownMotion.started=0;
        presentDropdown(target);
        if(!opening&&panel!=requestedPanel)changePanel(changingTab);
        return;
    }
    if(opening&&!IsWindowVisible(dropdown)){
        const auto before=now.QuadPart;
        presentDropdown({1.0/255,changingTab?0.0:-6.0});
        // Let the full fade run after the first layout and its synchronous paint have finished.
        QueryPerformanceCounter(&now);
        if(dropdownTrace)log(L"Dropdown prepared in "+std::to_wstring(1000.0*(now.QuadPart-before)/motionFrequency)+L" ms");
    }
    const int duration=opening?(changingTab?100:170):(changingTab?72:112);
    const double range=std::abs(target.opacity-dropdownPose.opacity);
    dropdownMotion={dropdownPose,target,std::max(45,static_cast<int>(std::lround(duration*range))),0,now.QuadPart,now.QuadPart,0};
    if(dropdownTrace)dropdownTrace->begin(ticks());
    scheduleFrame();
}

void App::animateDropdown(long long now) {
    if(!dropdownMotion.started)return;
    const double elapsed=std::max(0LL,now-dropdownMotion.started)*1000.0/motionFrequency;
    const double t=std::min(1.0,elapsed/dropdownMotion.duration);
    const bool opening=dropdownMotion.to.opacity>dropdownMotion.from.opacity;
    const double eased=std::lerp(t,opening?ui::ease(t):t*t,.45);
    const double offset=std::lerp(dropdownMotion.from.offset,dropdownMotion.to.offset,eased);
    double opacity=std::lerp(dropdownMotion.from.opacity,dropdownMotion.to.opacity,eased);
    if(t<1)opacity=std::clamp(opacity,1.0/255,254.0/255);
    auto* sample=dropdownTrace?dropdownTrace->beginFrame(elapsed):nullptr;
    const auto before=sample?ui::CapsuleTrace::Clock::now():ui::CapsuleTrace::Clock::time_point{};
    presentDropdown({opacity,offset},sample);
    if(sample)sample->layoutMs=ui::CapsuleTrace::milliseconds(ui::CapsuleTrace::Clock::now()-before)-sample->surfaceMs;
    dropdownMotion.maxInterval=std::max(dropdownMotion.maxInterval,1000.0*(now-dropdownMotion.last)/motionFrequency);
    dropdownMotion.last=now;
    ++dropdownMotion.updates;
    if(t<1)return;
    dropdownMotion.started=0;
    logCapsuleTrace(dropdownTrace.get(),L"dropdown",L"settled");
    log(L"Dropdown "+std::wstring(opening?L"opened":L"closed")+L" at "+std::to_wstring(displayHz)+
        L" Hz in "+std::to_wstring(elapsed)+L" ms; updates="+std::to_wstring(dropdownMotion.updates)+
        L"; largest update interval="+std::to_wstring(dropdownMotion.maxInterval)+L" ms");
    if(!opening&&panel!=requestedPanel)changePanel(requestedPanel!=Panel::closed);
    else if(!GetCapture()&&std::exchange(refreshRadioPanel,false)&&panel==Panel::control&&controlPage==ControlPage::overview){
        panelWidgets();layoutDropdown();
    }
}

bool App::overDropdown(POINT position) const {
    if(!dropdown||!IsWindowVisible(dropdown))return false;
    RECT r{};
    GetWindowRect(dropdown,&r);
    return ui::SurfaceShape{width(r),height(r),p(cfg.corner)}.contains(position.x-r.left,position.y-r.top);
}

void App::changePanel(bool changingTab) {
    panel=requestedPanel;
    panelModule=panel==Panel::fresh?0:selectedModule;
    refreshRadioPanel=false;
    if(panel!=Panel::control)audio.clear(); // Other apps' audio sessions are held only for the mixer.
    if(panel==Panel::calendar){refreshAdditionalClocks();changeCalendarMonth(0);}
    else SetWindowTextW(dropdown,panel==Panel::monitor?L"DesktopExtension システム監視":L"DesktopExtension 詳細");
    if(panel==Panel::control){
        controlPage=requestedControlPage;
        audio.clear();
        if(controlPage==ControlPage::mixer)audio=audioStreams();
        requestRadios();
    }
    if(panel==Panel::weather){
        weatherHourOffset=weatherWheelRemainder=0;
        SetWindowTextW(dropdown,L"DesktopExtension 天気");
        if(weather){weather->update(cfg.city);forecast=weather->values();}
    }else if(weatherAccessibility)describeWeather();
    if(panel==Panel::tray){
        trayPage=0;
        SetWindowTextW(dropdown,L"DesktopExtension 常駐アプリ");
        trayApps.refresh();
    }
    if(panel==Panel::notice&&services){services->markRead();snapshot.unread=0;InvalidateRect(barItems[5].button,nullptr,FALSE);}
    if(panel==Panel::media)SetTimer(bar,mediaTimer,230,nullptr);
    else KillTimer(bar,mediaTimer);
    if(panel!=Panel::monitor)telemetry.update(false);
    panelWidgets();
    refreshDockVisibility();
    if(panel!=Panel::closed){layoutDropdown();startDropdown(true,changingTab);}
}

void App::setPanel(Panel next,int module,ControlPage detailPage) {
    if(full&&next!=Panel::closed)return;
    if(next==Panel::control&&panel==next&&requestedPanel==next&&controlPage!=detailPage){
        controlPage=detailPage;
        audio.clear();
        if(controlPage==ControlPage::mixer)audio=audioStreams();
        panelWidgets();layoutDropdown();
    }
    if(next==Panel::closed)module=0;
    else if(next==Panel::tray)module=trayModule;
    else if(!module){
        const auto tab=std::find(modulePanels.begin()+2,modulePanels.end(),next);
        if(tab!=modulePanels.end())module=static_cast<int>(tab-modulePanels.begin())+1;
    }
    const int previous=std::exchange(selectedModule,module);
    if(previous!=module){
        if(auto button=moduleButton(previous))InvalidateRect(button,nullptr,FALSE);
        if(auto button=moduleButton(module))InvalidateRect(button,nullptr,FALSE);
    }
    if(next==requestedPanel&&!full)return;
    requestedPanel=next;
    requestedControlPage=detailPage;
    dismissAfter=ticks()+300;
    if(panel==next){
        if(next!=Panel::closed)startDropdown(true);
    }else if(IsWindowVisible(dropdown))startDropdown(false,next!=Panel::closed);
    else changePanel();
}
} // namespace dx
