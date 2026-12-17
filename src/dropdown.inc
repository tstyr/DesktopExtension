bool App::animationsEnabled() const {
    BOOL enabled=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&enabled,0);
    return enabled&&!cfg.reduceMotion;
}

void App::layoutDropdown() {
    if(!dropdown||panel==Panel::closed)return;
    SIZE size{};
    switch(panel){
    case Panel::media:size={446,211};break;
    case Panel::notice:size={466,378};break;
    case Panel::control:size={430,controlPage==ControlPage::overview?(radio.battery.empty()?374:396):340};break;
    case Panel::monitor:size={422,278};break;
    case Panel::wallpaper:size={480,312};break;
    case Panel::weather:size={482,395};break;
    case Panel::fresh:size={416,126};break;
    default:return;
    }
    const auto& monitorBounds=screen.rcMonitor;
    RECT anchor{};
    if(!GetWindowRect(bar,&anchor))return;
    const int y=anchor.bottom+p(7);
    const int w=std::min(p(size.cx),width(monitorBounds)-p(20));
    const int h=std::min(p(size.cy)-dropdownInset(),static_cast<int>(screen.rcWork.bottom)-y-p(8));
    if(w<=0||h<=0)return;
    const auto x=std::clamp<LONG>(anchor.left+(width(anchor)-w)/2,monitorBounds.left,monitorBounds.right-w);
    RECT bounds{};
    GetWindowRect(dropdown,&bounds);
    const bool changed=width(bounds)!=w||height(bounds)!=h||bounds.left!=x||bounds.top!=y;
    const bool wasFullyOpen=dropdownSize.cy&&reveal.height==dropdownSize.cy&&!reveal.started;
    dropdownSize={w,h};
    if(changed){
        SetWindowPos(dropdown,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
        if(reveal.height>0){
            const int visible=wasFullyOpen?h:std::min<int>(reveal.height,h);
            reveal.height=visible;
            ui::clipSurface(dropdown,w,h,p(cfg.corner),visible);
            syncSurface(dropdown);
            if(reveal.started&&reveal.to>0)startReveal(h);
        }
    }
    RedrawWindow(dropdown,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE);
}

void App::showDropdownHeight(int height) {
    if(!dropdown||height==reveal.height)return;
    const bool growing=height>reveal.height;
    reveal.height=height;
    if(!height){
        dropdownSurface.hide();
        ShowWindow(dropdown,SW_HIDE);
        return;
    }
    ui::clipSurface(dropdown,dropdownSize.cx,dropdownSize.cy,p(cfg.corner),height,growing);
    if(IsWindowVisible(dropdown)){
        dropdownSurface.revealHeight(height);
        return;
    }
    ShowWindow(dropdown,SW_SHOWNOACTIVATE);
    syncSurface(dropdown);
    if(panel!=Panel::fresh)SetForegroundWindow(dropdown);
}

void App::startReveal(int height) {
    if(!full&&reveal.started&&reveal.to==height)return;
    if(reveal.height==height||full||!motionFrequency||!animationsEnabled()){
        reveal.started=0;
        showDropdownHeight(height);
        if(!height&&panel!=requestedPanel)changePanel();
        return;
    }
    const int duration=height>reveal.height?ui::openDuration:requestedPanel==Panel::closed?ui::closeDuration:120;
    const double distance=std::abs(height-reveal.height)/static_cast<double>(std::max(1L,dropdownSize.cy));
    const int from=reveal.height;
    if(height>0&&!reveal.height)showDropdownHeight(1);
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    reveal={from,height,reveal.height,std::max(72,static_cast<int>(duration*distance)),0,now.QuadPart,now.QuadPart,0};
    scheduleFrame();
}

void App::animateDropdown(long long now) {
    if(!reveal.started)return;
    const double elapsed=std::max(0LL,now-reveal.started)*1000.0/motionFrequency;
    const double t=std::min(1.0,elapsed/reveal.duration);
    const double eased=std::lerp(t,reveal.to>reveal.from?ui::ease(t):t*t,.7);
    int visible=static_cast<int>(std::lround(std::lerp(static_cast<double>(reveal.from),static_cast<double>(reveal.to),eased)));
    if(t<1)visible=std::clamp(visible,1,std::max(1,std::max(reveal.from,reveal.to)-1));
    if(visible!=reveal.height){
        if(reveal.last)reveal.maxInterval=std::max(reveal.maxInterval,1000.0*(now-reveal.last)/motionFrequency);
        reveal.last=now;
        ++reveal.updates;
        showDropdownHeight(visible);
    }
    if(t<1)return;
    reveal.started=0;
    log(L"Dropdown "+std::wstring(reveal.to?L"opened":L"closed")+L" at "+std::to_wstring(displayHz)+
        L" Hz in "+std::to_wstring(elapsed)+L" ms; updates="+std::to_wstring(reveal.updates)+
        L"; largest update interval="+std::to_wstring(reveal.maxInterval)+L" ms");
    if(!reveal.to&&panel!=requestedPanel)changePanel();
    else if(std::exchange(refreshRadioPanel,false)&&panel==Panel::control&&controlPage==ControlPage::overview){
        panelWidgets();layoutDropdown();
    }
}

bool App::overDropdown(POINT position) const {
    if(!dropdown||!reveal.height||!IsWindowVisible(dropdown))return false;
    RECT r{};
    GetWindowRect(dropdown,&r);
    return position.y<r.top+reveal.height&&ui::SurfaceShape{width(r),height(r),p(cfg.corner)}.contains(position.x-r.left,position.y-r.top);
}

void App::changePanel() {
    panel=requestedPanel;
    refreshRadioPanel=false;
    clearTip();
    if(panel==Panel::control){
        controlPage=requestedControlPage;
        audio.clear();
        if(controlPage==ControlPage::mixer)audio=audioStreams();
        requestRadios();
    }
    if(panel==Panel::notice&&services){services->markRead();snapshot.unread=0;InvalidateRect(barItems[5].button,nullptr,FALSE);}
    if(panel==Panel::media)SetTimer(bar,mediaTimer,230,nullptr);
    else KillTimer(bar,mediaTimer);
    if(panel!=Panel::monitor)telemetry.update(false);
    panelWidgets();
    refreshDockVisibility();
    if(panel!=Panel::closed){layoutDropdown();startReveal(dropdownSize.cy);}
}

void App::setPanel(Panel next,int module,ControlPage detailPage) {
    if(full&&next!=Panel::closed)return;
    if(next==Panel::control&&panel==next&&requestedPanel==next&&controlPage!=detailPage){
        controlPage=detailPage;
        audio.clear();
        if(controlPage==ControlPage::mixer)audio=audioStreams();
        panelWidgets();layoutDropdown();
    }
    if(next==requestedPanel&&!full)return;
    requestedPanel=next;
    requestedControlPage=detailPage;
    const auto tab=std::find(modulePanels.begin()+2,modulePanels.end(),next);
    const int previous=std::exchange(selectedModule,module?module:tab==modulePanels.end()?0:static_cast<int>(tab-modulePanels.begin())+1);
    if(next==Panel::closed)selectedModule=0;
    if(previous)InvalidateRect(barItems[previous-1].button,nullptr,FALSE);
    if(selectedModule)InvalidateRect(barItems[selectedModule-1].button,nullptr,FALSE);
    dismissAfter=ticks()+300;
    if(panel==next){
        if(next!=Panel::closed)startReveal(dropdownSize.cy);
    }else if(reveal.height)startReveal(0);
    else changePanel();
}
