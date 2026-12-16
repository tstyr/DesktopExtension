void App::refreshWindows() {
    tracker.refresh();
    std::vector<DockItem> next;
    auto add=[&](const std::wstring& exe,const std::wstring& title,HWND hwnd) {
        if(exe.empty()) return;
        auto key=std::find_if(next.begin(),next.end(),[&](auto& item){return equal(item.exe,exe);});
        if(key==next.end()){
            if(next.size()>=14)return;
            next.push_back({exe,title,{}});key=std::prev(next.end());
        }
        if(hwnd)key->windows.push_back(hwnd);
    };
    for(auto& pin:cfg.pins)add(pin,filename(pin),nullptr);
    for(auto& record:tracker.entries())add(record.path,record.title,record.hwnd);
    struct MinimizedContext { decltype(add)& insert; } context{add};
    EnumWindows([](HWND hwnd,LPARAM args)->BOOL {
        if(!IsWindowVisible(hwnd)||!IsIconic(hwnd)||GetWindow(hwnd,GW_OWNER)||
            (GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOOLWINDOW))return TRUE;
        DWORD pid{},cloaked{};GetWindowThreadProcessId(hwnd,&pid);
        DwmGetWindowAttribute(hwnd,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
        if(pid!=GetCurrentProcessId()&&!cloaked){
            auto title=windowText(hwnd);
            if(!title.empty())reinterpret_cast<MinimizedContext*>(args)->insert(processPath(hwnd),title,hwnd);
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&context));
    const bool same=next.size()==dockItems.size()&&std::equal(next.begin(),next.end(),dockItems.begin(),
        [](auto& a,auto& b){return equal(a.exe,b.exe)&&a.windows==b.windows;});
    dockItems=std::move(next);
    if (!same||dockChildren.empty()) {
        closePreview();
        for (HWND hwnd:dockChildren)DestroyWindow(hwnd);
        dockChildren.clear();
        dockChildren.push_back(button(dock,L"アプリ一覧",dockId,0,0,0));
        for(size_t i=0;i<dockItems.size();++i){
            dockChildren.push_back(button(dock,dockItems[i].title.c_str(),dockId+1+static_cast<int>(i),0,0,0));
            icon(dockItems[i].exe);
        }
        layoutDock();
    }
    policy();
    refreshDockVisibility();
}
void App::layoutDock() {
    if(!dock)return;
    MONITORINFO displayInfo{sizeof(displayInfo)};
    GetMonitorInfoW(monitor,&displayInfo);
    const int bottom=(shellHidden?screen.rcMonitor.bottom:displayInfo.rcWork.bottom)-p(8);
    const int count=std::max(1,static_cast<int>(dockChildren.size()));
    const int slot=std::clamp((width(screen.rcMonitor)-p(42))/count,p(25),p(58));
    const int w=p(22)+slot*count,h=p(67),x=screen.rcMonitor.left+(width(screen.rcMonitor)-w)/2;
    dockRect={x,bottom-h,x+w,bottom};
    SetWindowPos(dock,HWND_TOPMOST,x,bottom-h+static_cast<int>(dockOffset),w,h,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    crop(dock,w,h,p(22));
    for(int i=0;i<static_cast<int>(dockChildren.size());++i)
        SetWindowPos(dockChildren[i],nullptr,p(10)+i*slot,p(3),slot,h-p(7),SWP_NOACTIVATE|SWP_NOZORDER);
    syncSurface(dock);
    InvalidateRect(dock,nullptr,FALSE);
}
void App::refreshDockVisibility() {
    if(!dock||!bar)return;
    bool overlap=tracker.overlaps(dockRect);
    if(overlap!=dockOverlap)log(overlap?L"Dock overlap":L"Dock clear");
    dockOverlap=overlap;
    const bool show=!full&&(cfg.dockAlways||!dockOverlap||dockForced||dockMenuOpen);
    if(show!=dockShown){
        dockShown=show;
        if(show){
            if(!IsWindowVisible(dock))dockOffset=p(65);
            ShowWindow(dock,SW_SHOWNOACTIVATE);
            layoutDock();
        } else {hover=-1;closePreview();}
        BOOL animation=TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animation,0);
        dockFrom=dockOffset;dockTo=show?0.0:static_cast<double>(p(68));dockStart=ticks();
        if(cfg.reduceMotion||!animation||full){
            dockOffset=dockTo;dockStart=0;
            if(!show){ShowWindow(dock,SW_HIDE);dockSurface.hide();}else layoutDock();
        }else SetTimer(bar,dockTimer,10,nullptr);
        log(show?L"Dock shown":L"Dock hidden");
    }
    if(!full&&((dockOverlap&&!cfg.dockAlways)||panel!=Panel::closed))
        SetTimer(bar,edgeTimer,60,nullptr);
    else {KillTimer(bar,edgeTimer);edgeSince=0;dockForced=false;}
}
void App::selectDock(int at) {
    if(at==0){showTool(Tool::apps);return;}
    if(--at<0||static_cast<size_t>(at)>=dockItems.size())return;
    auto item=dockItems[at];
    if(item.windows.empty()){launchTarget(item.exe);return;}
    if(item.windows.size()==1){activate(item.windows.front());return;}
    auto menu=CreatePopupMenu();
    for(size_t i=0;i<item.windows.size();++i)
        AppendMenuW(menu,MF_STRING,1+i,windowText(item.windows[i]).c_str());
    POINT point{};GetCursorPos(&point);
    dockMenuOpen=true;SetForegroundWindow(dock);
    const int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_BOTTOMALIGN,point.x,dockRect.top,0,dock,nullptr);
    dockMenuOpen=false;DestroyMenu(menu);
    if(choice>0&&static_cast<size_t>(choice)<=item.windows.size())activate(item.windows[choice-1]);
}
void App::contextDock(int at) {
    if(at==0){showTool(Tool::settings);return;}
    if(--at<0||static_cast<size_t>(at)>=dockItems.size())return;
    auto item=dockItems[at];
    auto pin=std::find_if(cfg.pins.begin(),cfg.pins.end(),[&](auto& value){return equal(value,item.exe);});
    auto menu=CreatePopupMenu();
    AppendMenuW(menu,MF_STRING,1,pin==cfg.pins.end()?L"Dock にピン留め":L"ピン留めを外す");
    AppendMenuW(menu,MF_STRING,2,L"アプリを起動");
    if(item.windows.size()==1)AppendMenuW(menu,MF_STRING,3,L"ウィンドウを閉じる");
    if(pin!=cfg.pins.end()){AppendMenuW(menu,MF_STRING,4,L"左へ移動");AppendMenuW(menu,MF_STRING,5,L"右へ移動");}
    POINT point{};GetCursorPos(&point);
    dockMenuOpen=true;SetForegroundWindow(dock);
    const UINT choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_BOTTOMALIGN,point.x,dockRect.top,0,dock,nullptr);
    dockMenuOpen=false;DestroyMenu(menu);
    if(choice==1){
        if(pin!=cfg.pins.end())cfg.pins.erase(pin);
        else if(cfg.pins.size()<24)cfg.pins.push_back(item.exe);
    }
    if(choice==2)launchTarget(item.exe);
    if(choice==3&&IsWindow(item.windows.front()))PostMessageW(item.windows.front(),WM_CLOSE,0,0);
    if(choice==4&&pin!=cfg.pins.end()&&pin!=cfg.pins.begin())std::iter_swap(pin,pin-1);
    if(choice==5&&pin!=cfg.pins.end()&&pin+1!=cfg.pins.end())std::iter_swap(pin,pin+1);
    if(choice){dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);refreshWindows();}
}
void App::closePreview() {
    if(thumbnail){DwmUnregisterThumbnail(thumbnail);thumbnail=nullptr;}
    if(preview)ShowWindow(preview,SW_HIDE);
    previewSurface.hide();
}
void App::dockPreview(int at) {
    closePreview();
    if(--at<0||static_cast<size_t>(at)>=dockItems.size()||dockItems[at].windows.empty())return;
    auto& item=dockItems[at];
    if(!preview)preview=window(previewClass,L"Dock プレビュー",WS_POPUP,WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST);
    if(!preview)return;
    previewTitle=item.title;
    int w=p(244),h=p(144);
    auto source=item.windows.front();
    if(!IsIconic(source)&&SUCCEEDED(DwmRegisterThumbnail(preview,source,&thumbnail))){
        SIZE natural{}; DwmQueryThumbnailSourceSize(thumbnail,&natural);
        const auto ratio=std::min(static_cast<double>(w-p(12))/std::max(1L,natural.cx),
            static_cast<double>(h-p(28))/std::max(1L,natural.cy));
        const int iw=static_cast<int>(natural.cx*ratio),ih=static_cast<int>(natural.cy*ratio);
        DWM_THUMBNAIL_PROPERTIES props{};
        props.dwFlags=DWM_TNP_RECTDESTINATION|DWM_TNP_VISIBLE|DWM_TNP_OPACITY;
        props.fVisible=TRUE;props.opacity=255;props.rcDestination={(w-iw)/2,p(5),(w+iw)/2,p(5)+ih};
        if(FAILED(DwmUpdateThumbnailProperties(thumbnail,&props))){DwmUnregisterThumbnail(thumbnail);thumbnail=nullptr;}
    }
    if(!thumbnail)h=p(34);
    POINT cursor{};GetCursorPos(&cursor);
    int x=std::clamp(static_cast<int>(cursor.x)-w/2,static_cast<int>(screen.rcMonitor.left),static_cast<int>(screen.rcMonitor.right)-w);
    SetWindowPos(preview,HWND_TOPMOST,x,dockRect.top-h-p(5),w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    crop(preview,w,h,p(13));syncSurface(preview);InvalidateRect(preview,nullptr,FALSE);
}
void App::drawDock(HDC dc,RECT rect) {
    fill(dc,rect,dockGlass?ui::clearInk:palette().base);
    if(!dockGlass)rounded(dc,rect,p(24),palette().line,true);
}
void App::hoverDock(int at) {
    if(sourceHover==at)return;
    sourceHover=at;
    if(magnification.size()!=dockChildren.size())magnification.assign(dockChildren.size(),0);
    magnifyFrom=magnification;
    magnifyStart=ticks();
    SetTimer(bar,dockTimer,10,nullptr);
}
void App::animateDock() {
    const auto now=ticks();
    if(dockStart){
        const auto age=now-dockStart;
        dockOffset=dockFrom+(dockTo-dockFrom)*ui::ease(static_cast<double>(age)/ui::dockDuration);
        if(age>=ui::dockDuration){
            dockStart=0;
            if(!dockShown){ShowWindow(dock,SW_HIDE);dockSurface.hide();}
        }
        if(dockShown||dockStart)SetWindowPos(dock,nullptr,dockRect.left,dockRect.top+static_cast<int>(dockOffset),
            0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        syncSurface(dock);
    }
    if(magnifyStart){
        const auto age=now-magnifyStart;
        const auto blend=ui::ease(static_cast<double>(age)/ui::hoverDuration);
        for(size_t i=0;i<magnification.size()&&i<dockChildren.size();++i){
            const int distance=std::abs(static_cast<int>(i)-sourceHover);
            const double ending=sourceHover<0?0:distance==0?1:distance==1?.39:0;
            const auto value=magnifyFrom[i]+(ending-magnifyFrom[i])*blend;
            if(std::abs(value-magnification[i])>.009||age>=ui::hoverDuration){
                magnification[i]=value;InvalidateRect(dockChildren[i],nullptr,FALSE);
            }
        }
        if(age>=ui::hoverDuration)magnifyStart=0;
    }
    if(!dockStart&&!magnifyStart)KillTimer(bar,dockTimer);
}
void App::drawButton(const DRAWITEMSTRUCT& item,HWND parent) {
    const auto& c=palette();
    auto r=item.rcItem;
    auto dc=item.hDC;
    const auto id=static_cast<int>(item.CtlID);
    const bool onBar=parent==bar,onDock=parent==dock,onTool=parent==tool;
    const bool isNav=onTool&&id>=nav&&id<nav+static_cast<int>(pages.size());
    const bool selected=isNav&&id==nav+page;
    const bool isHover=GetPropW(item.hwndItem,buttonHover)!=nullptr;
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    const bool focused=(item.itemState&ODS_FOCUS)!=0;
    const bool disabled=(item.itemState&ODS_DISABLED)!=0;
    const auto tint=disabled?c.quiet:c.text;
    const bool controlRow=onBar&&panel==Panel::control&&controlPage==ControlPage::overview&&(id==detail+8||id==detail+12);
    const auto background=controlRow?ui::mix(c.base,c.card,.36):(onBar&&barGlass)||(onDock&&dockGlass)?ui::clearInk:isNav?c.sidebar:c.base;
    const auto caption=windowText(item.hwndItem);
    ui::fill(dc,r,background);
    const auto centered=[&](Glyph glyph,int size,COLORREF color){
        ui::icon(dc,glyph,symbolAt((width(r)-size)/2,(height(r)-size)/2,size),color);
    };
    RECT cardBox=r;
    InflateRect(&cardBox,-p(2),-p(2));
    if(onDock){
        const auto at=id-dockId;
        const auto scale=at>=0&&static_cast<size_t>(at)<magnification.size()?magnification[at]:0.0;
        const int size=std::clamp(p(ui::dockIcon)+static_cast<int>(p(ui::dockIconHover-ui::dockIcon)*scale),p(14),std::max(p(14),width(r)-p(3)));
        const int mid=width(r)/2,bottom=height(r)-p(2);
        if(at==0){
            const int box=std::min(p(38),width(r)-p(3));
            ui::card(dc,{mid-box/2,(height(r)-box)/2-p(2),mid+box/2,(height(r)+box)/2-p(2)},p(11),isHover?c.hover:c.card,c.line);
            centered(Glyph::grid,p(20),c.accent);
        }else if(at>0&&static_cast<size_t>(at)<=dockItems.size()){
            const auto& app=dockItems[at-1];
            auto appIcon=icon(app.exe);
            if(appIcon)DrawIconEx(dc,(width(r)-size)/2,(height(r)-size)/2-p(3),appIcon,size,size,0,nullptr,DI_NORMAL);
            else centered(Glyph::apps,p(21),c.quiet);
            const auto active=GetForegroundWindow();
            const bool running=!app.windows.empty();
            const bool front=std::find(app.windows.begin(),app.windows.end(),active)!=app.windows.end();
            if(running)ui::card(dc,{mid-p(front?6:2),bottom-p(4),mid+p(front?6:2),bottom},p(2),front?c.accent:c.quiet);
        }
        return;
    }
    if(onBar&&id>=1&&id<=9){
        if(pressed||focused||isHover)
            ui::card(dc,cardBox,p(12),pressed||focused?c.hover:c.raised,focused?c.focus:CLR_INVALID);
        else if(id==3&&!snapshot.media.title.empty())
            ui::card(dc,cardBox,p(12),ui::mix(c.base,c.raised,.44),ui::mix(c.raised,c.line,.42));
        auto glyph=moduleGlyphs[id-1];
        if(id==4||id==5||id==9||(id==3&&!snapshot.media.title.empty())){
            if(id==3&&!snapshot.media.artwork.empty())drawArtwork(dc,symbolAt(p(7),p(6),p(22)));
            else ui::icon(dc,glyph,symbolAt(p(7),p(8),p(17)),c.accent);
            if(id==4){
                surfaceText(dc,L"CPU "+pct(metrics.cpu),{p(31),p(1),r.right-p(4),p(17)},smallFont,tint);
                surfaceText(dc,L"RAM "+pct(metrics.ram),{p(31),p(17),r.right-p(4),p(33)},smallFont,c.quiet);
            }else surfaceText(dc,caption,{p(31),0,r.right-p(4),r.bottom},id==5?mono:font,tint);
        }else {
            centered(glyph,p(18),id==1?c.accent:tint);
            if(id==6&&snapshot.unread){
                std::wstring count=snapshot.unread>9?L"9+":std::to_wstring(snapshot.unread);
                const RECT badge{r.right-p(19),p(2),r.right-p(3),p(16)};
                ui::card(dc,badge,p(7),c.accent);
                ui::label(dc,count,badge,smallFont,c.base,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
            }
        }
        return;
    }
    if(onTool&&id>=setting+100&&id<setting+106&&page==4){
        const auto at=static_cast<size_t>(id-setting-100);
        if(at>=galleryDisplayed.size())return;
        const auto& path=galleryDisplayed[at];
        const bool chosen=galleryChoice==static_cast<int>(at);
        ui::card(dc,cardBox,p(12),chosen||isHover?c.hover:c.card,chosen?c.focus:c.line);
        RECT picture{p(7),p(7),r.right-p(7),p(72)};
        const bool ready=thumbs&&thumbs->draw(dc,picture,path);
        if(!ready)ui::icon(dc,isVideo(path)?Glyph::play:Glyph::wallpaper,
            symbolAt((width(r)-p(22))/2,p(29),p(22)),c.accent);
        if(isVideo(path)){
            ui::card(dc,{r.right-p(29),p(50),r.right-p(8),p(70)},p(6),c.card);
            ui::icon(dc,Glyph::play,symbolAt(r.right-p(26),p(52),p(15)),c.accent);
        }
        surfaceText(dc,caption,{p(8),p(76),r.right-p(7),r.bottom-p(5)},smallFont,c.text);
        return;
    }
    if(onTool&&page==1&&(id==setting+6||id==setting+7)){
        const bool chosen=cfg.glass==(id==setting+6);
        ui::card(dc,cardBox,p(15),isHover?c.hover:c.card,chosen?c.focus:c.line);
        const int y=p(13);
        ui::card(dc,{p(13),y,p(105),y+p(21)},p(11),id==setting+6?ui::mix(c.raised,c.accent,.39):c.raised,c.line);
        if(chosen)ui::icon(dc,Glyph::check,symbolAt(r.right-p(31),p(13),p(17)),c.accent);
        surfaceText(dc,caption,{p(15),p(40),r.right-p(10),p(68)},bold,tint);
        return;
    }
    if(onTool&&page==1&&(id==setting+10||id==setting+58)){
        const bool enabled=id==setting+10?cfg.reduceMotion:cfg.wallAccent;
        ui::card(dc,cardBox,p(12),isHover?c.hover:c.card,focused?c.focus:c.line);
        const std::wstring_view name=id==setting+10?L"動きを抑制":L"壁紙と連動";
        surfaceText(dc,name,{p(13),0,r.right-p(56),r.bottom},font,tint);
        const int y=(height(r)-p(18))/2,x=r.right-p(49);
        ui::card(dc,{x,y,x+p(35),y+p(18)},p(9),enabled?c.accent:c.track);
        const int knob=x+p(enabled?19:3);
        ui::card(dc,{knob,y+p(3),knob+p(12),y+p(15)},p(6),enabled?c.base:c.text);
        return;
    }
    if(onTool&&id==setting+98){
        if(isHover||pressed)ui::card(dc,cardBox,p(8),c.hover);
        centered(Glyph::close,p(17),tint);return;
    }
    if(isNav){
        if(selected||isHover||pressed||focused)ui::card(dc,cardBox,p(9),selected?c.hover:c.raised,focused?c.focus:CLR_INVALID);
        if(selected)ui::card(dc,{p(5),p(9),p(8),r.bottom-p(8)},p(2),c.accent);
        ui::icon(dc,pageGlyphs[id-nav],symbolAt(p(15),(height(r)-p(17))/2,p(17)),selected?c.accent:c.quiet);
        surfaceText(dc,caption,{p(43),0,r.right-p(7),r.bottom},selected?bold:font,tint);
        return;
    }
    if(onBar&&id>=detail){
        const int choice=id-detail;
        if(panel==Panel::control&&controlPage==ControlPage::overview&&(choice==10||choice==11)){
            const bool network=choice==10;
            const auto detailText=network?radio.wifi:radio.bluetooth;
            const bool active=detailText==L"接続済み"||detailText==L"オン";
            ui::card(dc,cardBox,p(17),isHover||pressed?c.hover:active?ui::mix(c.card,c.accent,.13):c.card,active?ui::mix(c.line,c.accent,.35):c.line);
            ui::card(dc,{p(12),p(13),p(50),p(51)},p(19),active?ui::mix(c.card,c.accent,.22):c.raised);
            ui::icon(dc,network?Glyph::wifi:Glyph::bluetooth,symbolAt(p(21),p(22),p(20)),active?c.accent:c.quiet);
            surfaceText(dc,caption,{p(62),p(9),r.right-p(12),p(33)},bold,tint);
            surfaceText(dc,detailText,{p(62),p(34),r.right-p(12),p(55)},smallFont,c.quiet);
            return;
        }
        if(panel==Panel::media&&choice<=3){
            ui::card(dc,cardBox,p(choice==2?24:20),choice==2&&!disabled?ui::mix(c.accent,c.text,.10):isHover||pressed?c.hover:c.card,focused?c.focus:c.line);
            centered(choice==1?Glyph::previous:choice==3?Glyph::next:snapshot.media.playing?Glyph::pause:Glyph::play,p(22),
                choice==2&&!disabled?c.base:tint);return;
        }
        if(panel==Panel::control&&controlPage==ControlPage::overview&&(choice==8||choice==13)){
            ui::card(dc,cardBox,p(18),isHover||pressed?c.hover:c.card,focused?c.focus:c.line);
            centered(choice==8?Glyph::sound:Glyph::settings,p(17),tint);return;
        }
        if(choice==25){
            ui::card(dc,cardBox,p(10),isHover?c.hover:c.card,c.line);centered(Glyph::back,p(19),tint);return;
        }
        if(panel==Panel::control&&controlPage==ControlPage::overview&&(choice==9||choice==17)){
            ui::card(dc,cardBox,p(13),isHover?c.hover:c.card,c.line);
            ui::icon(dc,choice==9?Glyph::sound:Glyph::controls,symbolAt(p(13),p(10),p(19)),c.accent);
            surfaceText(dc,caption,{p(41),0,r.right-p(26),r.bottom},bold,tint);
            ui::icon(dc,Glyph::chevron,symbolAt(r.right-p(22),p(11),p(17)),c.quiet);return;
        }
    }
    ui::card(dc,cardBox,p(10),isHover||pressed||selected?c.hover:c.card,focused?c.focus:c.line);
    r.left+=p(8);r.right-=p(8);
    ui::label(dc,caption,r,font,tint,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
}

void App::reorderDock(int from,int to) {
    if(from<=0||to<=0||from==to||static_cast<size_t>(std::max(from,to))>dockItems.size())return;
    const auto source=dockItems[from-1].exe,destination=dockItems[to-1].exe;
    auto pinned=std::find_if(cfg.pins.begin(),cfg.pins.end(),[&](const auto& path){return equal(path,source);});
    if(pinned!=cfg.pins.end())cfg.pins.erase(pinned);
    if(cfg.pins.size()>=24)return;
    auto insert=std::find_if(cfg.pins.begin(),cfg.pins.end(),[&](const auto& path){return equal(path,destination);});
    if(insert!=cfg.pins.end()&&from<to)++insert;
    cfg.pins.insert(insert,source);
    dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);refreshWindows();
}
