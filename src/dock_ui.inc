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
    const int slot=std::clamp((width(screen.rcMonitor)-p(42))/count,p(25),p(53));
    const int w=p(20)+slot*count,h=p(65),x=screen.rcMonitor.left+(width(screen.rcMonitor)-w)/2;
    dockRect={x,bottom-h,x+w,bottom};
    SetWindowPos(dock,HWND_TOPMOST,x,bottom-h,w,h,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    crop(dock,w,h,p(22));
    for(int i=0;i<static_cast<int>(dockChildren.size());++i)
        SetWindowPos(dockChildren[i],nullptr,p(10)+i*slot,p(3),slot,h-p(7),SWP_NOACTIVATE|SWP_NOZORDER);
    InvalidateRect(dock,nullptr,FALSE);
}
void App::refreshDockVisibility() {
    if(!dock||!bar)return;
    bool overlap=tracker.overlaps(dockRect);
    if(overlap!=dockOverlap)log(overlap?L"Dock overlap":L"Dock clear");
    dockOverlap=overlap;
    const bool show=!full&&(cfg.dockAlways||!dockOverlap||dockForced||dockMenuOpen);
    if(show!=dockShown){
        dockShown=show;ShowWindow(dock,show?SW_SHOWNOACTIVATE:SW_HIDE);
        if(!show){hover=-1;closePreview();}
        log(show?L"Dock shown":L"Dock hidden");
    }
    if(!full&&(dockOverlap||show)&&!cfg.dockAlways)SetTimer(bar,edgeTimer,60,nullptr);
    else if(!full&&cfg.dockAlways)SetTimer(bar,edgeTimer,60,nullptr);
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
    crop(preview,w,h,p(12));InvalidateRect(preview,nullptr,FALSE);
}
void App::drawDock(HDC dc,RECT rect) {
    fill(dc,rect,dockGlass?RGB(0,0,0):palette().base);
    rounded(dc,rect,p(22),palette().line,true);
}
void App::drawButton(const DRAWITEMSTRUCT& item,HWND parent) {
    const auto& c=palette();
    auto r=item.rcItem;
    const bool onBar=parent==bar,onDock=parent==dock,isNav=parent==tool&&item.CtlID>=nav&&item.CtlID<nav+pages.size();
    const bool pressed=(item.itemState&(ODS_SELECTED|ODS_FOCUS))||(isNav&&item.CtlID==nav+static_cast<UINT>(page));
    fill(item.hDC,r,onBar&&barGlass||onDock&&dockGlass?RGB(0,0,0):isNav?c.sidebar:c.base);
    if(pressed||(!onBar&&!onDock)){
        RECT inner=r;InflateRect(&inner,-p(2),-p(2));
        rounded(item.hDC,inner,p(10),pressed?c.hover:c.card);
    }
    const auto caption=windowText(item.hwndItem);
    if(onDock){
        const auto at=static_cast<int>(item.CtlID)-dockId;
        const auto size=std::min(width(r)-p(4),p(hover==at?49:39));
        HICON image=at>0&&static_cast<size_t>(at)<=dockItems.size()?icon(dockItems[at-1].exe):LoadIconW(nullptr,IDI_APPLICATION);
        if(image)DrawIconEx(item.hDC,(width(r)-size)/2,(height(r)-size)/2-p(2),image,size,size,0,nullptr,DI_NORMAL);
        else drawText(item.hDC,caption,r,smallFont,c.text,DT_END_ELLIPSIS|DT_SINGLELINE|DT_CENTER|DT_VCENTER);
        if(at>0&&static_cast<size_t>(at)<=dockItems.size()&&!dockItems[at-1].windows.empty()){
            int middle=width(r)/2,bottom=height(r)-p(2);
            fill(item.hDC,{middle-p(2),bottom-p(3),middle+p(2),bottom},c.accent);
        }
        return;
    }
    r.left+=p(isNav?12:7);r.right-=p(7);
    if(onBar&&item.CtlID==3&&!snapshot.media.artwork.empty()){
        drawArtwork(item.hDC,{r.left,p(7),r.left+p(20),p(27)});r.left+=p(26);
    }
    drawText(item.hDC,caption,r,isNav||onBar&&item.CtlID<=9?bold:font,
        item.itemState&ODS_DISABLED?c.quiet:onBar&&item.CtlID==5?c.accent:c.text,
        (isNav?DT_LEFT:DT_CENTER)|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS);
}
