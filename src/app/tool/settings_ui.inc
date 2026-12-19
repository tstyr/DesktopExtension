void App::indexApps() {
    if(searchIndexStarted)return;
    searchIndexStarted=true;
    indexWorker=std::jthread([this,owner=bar](std::stop_token stop) {
        const auto apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        try{
            if(SUCCEEDED(apartment)){
                auto apps=installedApps();
                auto menu=startMenuApps(apps);
                {
                    std::lock_guard lock(index.mutex);
                    index.apps=std::move(apps);
                    index.menu=std::move(menu);
                    if(index.pending.empty()){
                        for(const auto& item:index.menu){
                            if(item.group.empty()&&item.kind==AppKind::application)index.pending.push_back(item.target);
                            if(index.pending.size()>=gridMaxItems)break;
                        }
                    }
                    index.ready=true;
                }
                PostMessageW(owner,appsReady,0,0);
                DockImages loader;
                while(!stop.stop_requested()){
                    std::wstring target;
                    {
                        std::unique_lock lock(index.mutex);
                        if(!index.work.wait(lock,stop,[this]{return !index.pending.empty();}))break;
                        target=std::move(index.pending.front());
                        index.pending.pop_front();
                        if(index.images.contains(target))continue;
                    }
                    auto image=std::make_shared<DockImages::Image>(loader.load(target));
                    {
                        std::lock_guard lock(index.mutex);
                        if(index.cachedOrder.size()>=192){
                            index.images.erase(index.cachedOrder.front());
                            index.cachedOrder.pop_front();
                        }
                        index.images.emplace(target,std::move(image));
                        index.cachedOrder.push_back(target);
                        if(!index.imagesPosted)index.imagesPosted=PostMessageW(owner,gridImagesReady,0,0)!=FALSE;
                    }
                }
            }
        }catch(...){
            log(L"App catalog or icon loading failed");
        }
        if(SUCCEEDED(apartment))CoUninitialize();
        {
            std::lock_guard lock(index.mutex);
            index.ready=true;
        }
        if(!stop.stop_requested())PostMessageW(owner,appsReady,0,0);
    });
}
void App::showTool(Tool type) {
    if(requestedPanel!=Panel::closed)setPanel(Panel::closed);
    bool fresh=tool==nullptr;
    endToolFade(); // Its image belongs to what the window showed until now.
    toolType=type;
    if(!tool)tool=window(panelClass,L"DesktopExtension",WS_POPUP|WS_SYSMENU|WS_CLIPCHILDREN,
        WS_EX_APPWINDOW|WS_EX_LAYERED,p(780),p(649));
    if(!tool)return;
    toolClosing=false;latestSearch.clear();searchSelectionExplicit=false;gridPage=0;gridFolders.clear();
    KillTimer(bar,searchTimer);
    SetWindowTextW(tool,type==Tool::settings?L"DesktopExtension 設定":type==Tool::search?
        L"DesktopExtension 検索":L"DesktopExtension アプリ一覧");
    const auto style=GetWindowLongPtrW(tool,GWL_STYLE);
    SetWindowLongPtrW(tool,GWL_STYLE,type==Tool::settings?style|WS_THICKFRAME:style&~WS_THICKFRAME);
    const COLORREF border=DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(tool,DWMWA_BORDER_COLOR,&border,sizeof(border));
    const auto corners=DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(tool,DWMWA_WINDOW_CORNER_PREFERENCE,&corners,sizeof(corners));
    const int w=std::min(p(type==Tool::search?668:type==Tool::settings?(settingsSize.cx?settingsSize.cx:805):780),width(screen.rcWork)-p(24));
    const int h=std::min(p(type==Tool::search?488:type==Tool::settings?(settingsSize.cy?settingsSize.cy:687):650),height(screen.rcWork)-p(24));
    const int x=screen.rcWork.left+(width(screen.rcWork)-w)/2;
    const int y=screen.rcWork.top+(height(screen.rcWork)-h)/(type==Tool::search?3:2);
    toolFinal={x,y,x+w,y+h}; crop(tool,w,h,p(23));
    BOOL animations=TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    if(fresh&&type!=Tool::apps&&animations&&!cfg.reduceMotion){
        toolStart=ticks();
        SetLayeredWindowAttributes(tool,0,40,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y+p(12),w,h,SWP_SHOWWINDOW|SWP_FRAMECHANGED);
        SetTimer(bar,toolTimer,10,nullptr);
    }else{
        toolStart=0;
        SetLayeredWindowAttributes(tool,0,255,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y,w,h,SWP_SHOWWINDOW|SWP_FRAMECHANGED);
    }
    buildTool();SetForegroundWindow(tool);
    if(find)SetFocus(find);
}
void App::closeTool() {
    if(!tool||toolClosing)return;
    endToolFade();
    BOOL animations=TRUE;SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    if(toolType!=Tool::search||!animations||cfg.reduceMotion){DestroyWindow(tool);return;}
    toolClosing=true;toolStart=ticks();
    SetTimer(bar,toolTimer,10,nullptr);
}
void App::animateTool() {
    if(!tool||!toolStart){KillTimer(bar,toolTimer);return;}
    const auto age=ticks()-toolStart;
    const auto amount=ui::ease(static_cast<double>(age)/ui::fadeDuration);
    const auto opacity=toolClosing?1-amount:amount;
    SetLayeredWindowAttributes(tool,0,static_cast<BYTE>(opacity*255),LWA_ALPHA);
    SetWindowPos(tool,nullptr,toolFinal.left,toolFinal.top+static_cast<int>((1-opacity)*p(12)),0,0,
        SWP_NOZORDER|SWP_NOSIZE|SWP_NOACTIVATE);
    if(age>=ui::fadeDuration){
        toolStart=0;KillTimer(bar,toolTimer);
        if(toolClosing)DestroyWindow(tool);
    }
}
namespace {
constexpr int recolorFade=220;
}
// Keeps the current look of the settings window above it while it changes underneath. A duration of
// 0 removes the image as soon as the new look is painted, so it appears in one frame, not in parts.
void App::beginToolFade(int duration) {
    if(!tool||toolType!=Tool::settings||!IsWindowVisible(tool)||toolStart||toolClosing||exiting)return;
    BOOL animations=TRUE;SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    if(!animations||cfg.reduceMotion)duration=0;
    if(toolFadePending){toolFadeLength=std::max(toolFadeLength,duration);return;}
    if(!toolFade.capture(tool,p(23))||!toolFade.show(1)){
        static bool reported;
        if(!std::exchange(reported,true))log(L"Settings transition image unavailable; drawing directly");
        endToolFade();
        return;
    }
    KillTimer(bar,toolFadeTimer);toolFadeStart=0;toolFadeLength=duration;
    // Posted messages come before WM_PAINT, so this runs once the change has been applied.
    toolFadePending=PostMessageW(bar,toolFadeReady,0,0)!=FALSE;
    if(!toolFadePending)endToolFade();
}
void App::startToolFade() {
    toolFadePending=false;
    if(!tool||!toolFade.active()){endToolFade();return;}
    // Finish the new look under the image before it is removed.
    RedrawWindow(tool,nullptr,nullptr,RDW_UPDATENOW|RDW_ALLCHILDREN);
    GdiFlush();
    if(toolFadeLength<=0){endToolFade();return;}
    toolFadeStart=ticks();
    if(!SetTimer(bar,toolFadeTimer,10,nullptr))endToolFade();
}
void App::animateToolFade() {
    if(!tool||!toolFadeStart){endToolFade();return;}
    const double progress=static_cast<double>(ticks()-toolFadeStart)/std::max(1,toolFadeLength);
    if(progress>=1||!toolFade.show(1-ui::ease(progress)))endToolFade();
}
void App::endToolFade() {
    KillTimer(bar,toolFadeTimer);
    toolFadeStart=0;toolFadeLength=0;toolFadePending=false;
    toolFade.reset();
}
void App::buildTool() {
    if(!tool)return;
    const auto focused=GetFocus();
    const int focusId=IsChild(tool,focused)?GetDlgCtrlID(focused):0;
    // WM_SETREDRAW would clear WS_VISIBLE, and DWM would then show no window for a frame. Nothing
    // paints until the message loop runs, so the controls are replaced and then painted at once.
    const bool settings=toolType==Tool::settings&&IsWindowVisible(tool);
    if(settings)beginToolFade(0);
    settingsBuilding=settings;
    for(auto* pane:{&settingsBody,&settingsNav}){
        if(pane->window)DestroyWindow(pane->window);
        pane->window=nullptr;pane->sections.clear();pane->rules.clear();pane->dragOffset=-1;
        pane->scrollHover=false;
    }
    settingsRows.clear();settingsLinks.clear();
    for(auto ctrl:toolChildren)if(IsWindow(ctrl))DestroyWindow(ctrl);
    gridButtons.clear();
    toolChildren.clear();find=nullptr;toolList=nullptr;gameEdit=nullptr;ruleEdit=nullptr;cityEdit=nullptr;
    galleryButtons.clear();
    RECT area{};GetClientRect(tool,&area);
    const int w=layoutUnits(width(area),dpi,cfg.uiScale),h=layoutUnits(height(area),dpi,cfg.uiScale);
    toolChildren.push_back(button(tool,L"閉じる",setting+98,w-50,11,34,33));
    if(toolType==Tool::settings) {
        buildSettings();
        settingsBuilding=false;
        // RDW_FRAME and RDW_ERASE: the controls were moved without redrawing, list frames included.
        if(settings)RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_FRAME|RDW_ERASE|RDW_ALLCHILDREN|RDW_UPDATENOW);
        if(focusId){
            auto replacement=GetDlgItem(tool,focusId);
            if(!replacement&&settingsNav.window)replacement=GetDlgItem(settingsNav.window,focusId);
            if(!replacement&&settingsBody.window)replacement=GetDlgItem(settingsBody.window,focusId);
            if(replacement){SetFocus(replacement);ensureSettingVisible(replacement);}
        }
    }
    else {
        const bool grid=toolType==Tool::apps;
        const int rowY=grid?gridSearchTop:19;
        find=child(tool,L"EDIT",L"",setting+90,grid?58:62,rowY+8,w-(grid?90:126),32,WS_TABSTOP|ES_AUTOHSCROLL);
        SendMessageW(find,WM_SETFONT,reinterpret_cast<WPARAM>(grid?font:heading),FALSE);
        if(grid){
            auto dc=GetDC(find);
            TEXTMETRICW textMetrics{};
            if(dc){
                const auto old=SelectObject(dc,font);
                GetTextMetricsW(dc,&textMetrics);
                SelectObject(dc,old);
                ReleaseDC(find,dc);
            }
            const int textHeight=textMetrics.tmHeight>0?textMetrics.tmHeight:p(20);
            SetWindowPos(find,nullptr,p(58),p(rowY)+(p(46)-textHeight)/2,area.right-p(90),textHeight,
                SWP_NOZORDER|SWP_NOACTIVATE);
            SendMessageW(find,EM_SETMARGINS,EC_LEFTMARGIN|EC_RIGHTMARGIN,0);
            SetWindowTextW(find,latestSearch.c_str());
        }
        SendMessageW(find,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(grid?L"アプリを検索":L"アプリ・ファイル・設定を検索"));
        toolChildren.push_back(find);
        if(grid){
            toolChildren.push_back(button(tool,L"上のフォルダーへ",setting+95,gridInset,17,30,30));
            positionGrid();
            toolChildren.push_back(button(tool,L"前へ",setting+96,w-220,h-36,55,28));
            toolChildren.push_back(button(tool,L"1 / 1",setting+97,w-161,h-36,78,28));
            toolChildren.push_back(button(tool,L"次へ",setting+99,w-79,h-36,58,28));
            EnableWindow(GetDlgItem(tool,setting+97),FALSE);
        }else{
            toolList=child(tool,L"LISTBOX",L"検索結果",setting+91,18,92,w-36,h-144,
                WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);
            SetWindowSubclass(toolList,scrollSkin,0,0);
            SendMessageW(toolList,LB_SETITEMHEIGHT,0,p(52));
            toolChildren.push_back(toolList);
        }
        indexApps();fillResults();
    }
    if(!gridButtons.empty()&&focusId)SetFocus(find);
    InvalidateRect(tool,nullptr,FALSE);
}
void App::requestFiles(const std::wstring& input) {
    if(!async)return;
    const auto queue=[&](AsyncFileSearch& lane){
        lane.pendingQuery=toolType==Tool::search&&input.size()>=2?input:std::wstring{};
        lane.result={};
        if(lane.pendingQuery.empty()||lane.running)return false;
        lane.running=true;
        return true;
    };
    bool startExact{},startSubstring{};
    {
        std::lock_guard lock(async->mutex);
        ++async->generation;
        startExact=queue(async->exactFiles);
        startSubstring=queue(async->substringFiles);
        filePending=!async->exactFiles.pendingQuery.empty();
        fileUnavailable=false;
    }
    // Exact names use a separate worker so a scan for an older partial query cannot delay them.
    const auto start=[state=async](AsyncFileSearch AsyncSurface::*member,FileSearchMode mode){
        std::thread([state,member,mode]{
            auto& lane=state.get()->*member;
            try{
                winrt::init_apartment();
                for(;;){
                    std::wstring query;
                    unsigned long long generation{};
                    {
                        std::lock_guard lock(state->mutex);
                        if(!state->owner||lane.pendingQuery.empty()){lane.running=false;break;}
                        query=std::exchange(lane.pendingQuery,{});
                        generation=state->generation;
                    }
                    FileQueryResult result;
                    try{result=searchFiles(query,mode);}
                    catch(...){result.status=E_FAIL;}
                    std::lock_guard lock(state->mutex);
                    if(state->owner&&state->generation==generation){
                        lane.result=std::move(result);
                        lane.completed=generation;
                        PostMessageW(state->owner,filesReady,0,0);
                    }
                }
                winrt::uninit_apartment();
            }catch(...){
                std::lock_guard lock(state->mutex);
                lane.running=false;
                lane.pendingQuery.clear();
                lane.result.status=E_FAIL;
                lane.completed=state->generation;
                if(state->owner)PostMessageW(state->owner,filesReady,0,0);
            }
        }).detach();
    };
    if(startExact)start(&AsyncSurface::exactFiles,FileSearchMode::exact);
    if(startSubstring)start(&AsyncSurface::substringFiles,FileSearchMode::substring);
}
#include "app/tool/app_grid.inc"
void App::fillResults() {
    if(toolType==Tool::apps){filterGrid();return;}
    if(!toolList)return;
    std::vector<AppItem> entries;
    {std::lock_guard lock(index.mutex);entries=index.apps;indexReady=index.ready;}
    const auto query=windowText(find);
    // A refill for the same query (late apps or files) keeps the row the user moved to.
    const auto selected=query==latestSearch?SendMessageW(toolList,LB_GETCURSEL,0,0):LB_ERR;
    const auto top=SendMessageW(toolList,LB_GETTOPINDEX,0,0);
    if(query!=latestSearch){
        latestSearch=query;
        searchSelectionExplicit=false;
        gridPage=0;
        requestFiles(query);
    }
    const std::array<AppItem,6> settings{
        AppItem{L"Windows の設定",L"ms-settings:",AppKind::settings},AppItem{L"サウンドの設定",L"ms-settings:sound",AppKind::settings},
        AppItem{L"通知の設定",L"ms-settings:notifications",AppKind::settings},AppItem{L"Wi-Fi の設定",L"ms-settings:network-wifi",AppKind::settings},
        AppItem{L"ディスプレイの設定",L"ms-settings:display",AppKind::settings},AppItem{L"Bluetooth の設定",L"ms-settings:bluetooth",AppKind::settings}};
    const auto contains=[&](const std::wstring& text){return matchesSearch(text,query);};
    const auto before=std::exchange(results,{});
    if(query.empty()&&!recentApps.empty())results=recentApps;
    else{
        for(auto& item:entries){
            if(contains(item.name))results.push_back(std::move(item));
            if(results.size()>=(query.empty()?8u:24u))break;
        }
    }
    if(!query.empty()){
        for(auto& item:settings)if(contains(item.name))results.push_back(item);
        if(async&&query.size()>=2){
            std::lock_guard lock(async->mutex);
            const auto& exact=async->exactFiles;
            const auto& substring=async->substringFiles;
            filePending=exact.completed!=async->generation||substring.completed!=async->generation;
            fileUnavailable=!filePending&&exact.result.items.empty()&&FAILED(substring.result.status);
            const size_t fileEnd=results.size()+18;
            const auto appendFiles=[&](const FileQueryResult& found){
                for(const auto& match:found.items){
                    if(results.size()>=fileEnd)break;
                    const auto duplicate=std::ranges::any_of(results,[&](const AppItem& item){
                        return item.kind==AppKind::file&&item.target==match.path;
                    });
                    if(!duplicate)results.push_back({match.name,match.path,AppKind::file});
                }
            };
            appendFiles(exact.result);
            appendFiles(substring.result);
        }
    }
    SendMessageW(toolList,WM_SETREDRAW,FALSE,0);
    SendMessageW(toolList,LB_RESETCONTENT,0,0);
    for(auto& item:results)SendMessageW(toolList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(item.name.c_str()));
    const auto row=keptRow(before,selected,results,searchSelectionExplicit);
    if(row>0)SendMessageW(toolList,LB_SETTOPINDEX,top,0);
    if(!results.empty())SendMessageW(toolList,LB_SETCURSEL,static_cast<WPARAM>(row),0);
    SendMessageW(toolList,WM_SETREDRAW,TRUE,0);
    ShowWindow(toolList,results.empty()?SW_HIDE:SW_SHOWNA);
    InvalidateRect(toolList,nullptr,FALSE);
    InvalidateRect(tool,nullptr,FALSE);
}
// Keys must act on the text in the box, not on rows the search debounce has yet to replace.
void App::flushSearch() {
    if(windowText(find)==latestSearch)return;
    KillTimer(bar,searchTimer);fillResults();
}
void App::openResult() {
    if(!toolList||toolClosing||windowText(find)!=latestSearch)return;
    const auto at=SendMessageW(toolList,LB_GETCURSEL,0,0);
    if(at<0||static_cast<size_t>(at)>=results.size())return;
    const auto item=results[at];
    if(item.kind==AppKind::application){
        std::erase_if(recentApps,[&](const auto& prior){return equal(prior.target,item.target);});
        recentApps.insert(recentApps.begin(),item);
        if(recentApps.size()>8)recentApps.pop_back();
    }
    launchTarget(item.target);closeTool();
}
#include "app/tool/settings_layout.inc"
void App::settingsCommand(int id,int event) {
    if(id==90&&event==EN_CHANGE){
        if(toolType==Tool::apps)filterGrid();
        else SetTimer(bar,searchTimer,125,nullptr);
        return;
    }
    if(id==98&&event==BN_CLICKED){closeTool();return;}
    if(id>=100&&id<100+galleryPageSize&&event==BN_CLICKED&&toolType==Tool::settings&&page==4){
        const int at=id-100;
        if(static_cast<size_t>(at)<galleryDisplayed.size()){
            if(galleryChoice==at)applyWallpaper(std::wstring(galleryDisplayed[at]),tool);
            else {galleryChoice=at;refreshGalleryIcons();}
        }
        return;
    }
    if(toolType==Tool::apps&&event==BN_CLICKED){
        if(id==95)leaveGridFolder();
        if(id==96||id==99)showGridPage(id==96?-1:1);
        return;
    }
    if(id==91&&toolType==Tool::search){
        if(event==LBN_SELCHANGE)searchSelectionExplicit=true;
        if(event==LBN_DBLCLK)openResult();
        return;
    }
    if(id==93&&event==LBN_DBLCLK&&toolList){
        auto at=SendMessageW(toolList,LB_GETCURSEL,0,0);
        if(at>=0&&static_cast<size_t>(at)<cfg.gallery.size())applyWallpaper(std::wstring(cfg.gallery[at]),tool);
        return;
    }
    if(event!=BN_CLICKED)return;
    bool changed=false,rebuild=true;
    ConfigEffects effects;
    // A theme or material choice only recolors the page: move the selection instead of rebuilding it.
    const auto select=[&](std::initializer_list<std::pair<int,bool>> choices){
        for(const auto& [choice,on]:choices){
            const auto control=settingsBody.window?GetDlgItem(settingsBody.window,setting+choice):nullptr;
            if(!control)return true;
            if(on)SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
            else RemovePropW(control,L"DesktopExtension.SettingSelected");
        }
        return false;
    };
    switch(id){
    case 1:showTool(Tool::search);return;
    case 2:showTool(Tool::apps);return;
    case 3:{
        auto path=selectFile(tool,L"DesktopExtension 設定\0*.json\0",true);
        if(!path.empty()&&!cfg.exportTo(path))MessageBoxW(tool,L"設定を書き出せませんでした。",L"設定",MB_OK|MB_ICONWARNING);
        return;
    }
    case 4:case 5:{
        Config next;
        if(id==4){
            auto path=selectFile(tool,L"DesktopExtension 設定\0*.json\0");
            if(path.empty())return;
            if(!Config::importFrom(path,next,true)){
                MessageBoxW(tool,L"設定ファイルを読み込めませんでした。",L"設定",MB_OK|MB_ICONWARNING);return;
            }
        }else if(MessageBoxW(tool,L"機能設定と外観を初期化します。壁紙の原本は保持されます。",L"初期化",MB_OKCANCEL|MB_ICONQUESTION)!=IDOK)return;
        // Stopping persistence deletes the saved history: confirm as toggle 46 does, otherwise keep saving.
        if(services&&configEffects(cfg,next).eraseHistory&&
            MessageBoxW(tool,L"保存した通知履歴を削除しますか？\n「キャンセル」の場合は永続履歴の保存を続けます。",L"永続履歴",
                MB_OKCANCEL|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDOK)next.persistNotices=true;
        // Safe mode never autosaves, so an explicit replacement (docs/recovery.md) is written here.
        const bool write=safe&&!exercise&&reviewAssets.empty();
        const auto file=dataPath()/L"settings.json";
        if(write)keepSavedHistory(Config::stored(file),next);
        if(exiting)return;
        effects=configEffects(cfg,next);cfg=std::move(next);changed=true;
        syncTrayApps();
        if(write&&!cfg.replaceFile(file))
            MessageBoxW(tool,L"設定を保存できませんでした。",L"設定",MB_OK|MB_ICONWARNING);
        if(services){
            if(effects.history)services->persistHistory(cfg.persistNotices);
            if(effects.notifications){
                if(cfg.notificationAccess)services->requestNotifications();
                else services->stopNotifications();
            }
        }
        if(!safe)refreshWallpaperTint();
        material();
        if(!safe||cfg.video.empty())startVideo(cfg.video);
        // Reset leaves the standard taskbar visible; only an imported file newly hides it.
        if(id==5||!cfg.hideTaskbar)taskbar(false);
        else if(effects.hideTaskbar)taskbar(true);
        break;
    }
    case 6:case 7:
        beginToolFade(recolorFade);cfg.glass=id==6;material();changed=true;
        rebuild=select({{6,cfg.glass},{7,!cfg.glass}});
        break;
    case 8:case 9:case 57:
        beginToolFade(recolorFade);cfg.systemTheme=id==57;if(id!=57)cfg.light=id==8;material();changed=true;
        rebuild=select({{8,!cfg.systemTheme&&cfg.light},{9,!cfg.systemTheme&&!cfg.light},{57,cfg.systemTheme}});
        break;
    case 10:cfg.reduceMotion=!cfg.reduceMotion;changed=true;break;
    case 11:cfg.reserveTop=!cfg.reserveTop;reserve();changed=true;break;
    case 12:case 13:case 14:{
        auto at=toolList?SendMessageW(toolList,LB_GETCURSEL,0,0):LB_ERR;
        if(at<0||static_cast<size_t>(at)>=cfg.modules.size())return;
        if(id==12&&at>0){std::swap(cfg.modules[at],cfg.modules[at-1]);--at;changed=true;}
        if(id==13&&static_cast<size_t>(at+1)<cfg.modules.size()){std::swap(cfg.modules[at],cfg.modules[at+1]);++at;changed=true;}
        if(id==14&&cfg.modules[at]!=5&&cfg.modules[at]!=7){cfg.modules.erase(cfg.modules.begin()+at);changed=true;}
        if(changed){buildTool();if(toolList)SendMessageW(toolList,LB_SETCURSEL,at,0);rebuild=false;}
        break;
    }
    case 15:{
        HMENU menu=CreatePopupMenu();
        for(int i=1;i<=9;++i)if(std::find(cfg.modules.begin(),cfg.modules.end(),i)==cfg.modules.end())AppendMenuW(menu,MF_STRING,i,modules[i-1]);
        POINT cursor{};GetCursorPos(&cursor);
        int choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,cursor.x,cursor.y,0,tool,nullptr);
        DestroyMenu(menu);
        if(choice){cfg.modules.push_back(choice);changed=true;}break;
    }
    case 16:case 17:cfg.dockAlways=id==17;changed=true;break;
    case 18:addWallpaper(tool);return;
    case 19:cfg.video.clear();startVideo({});changed=true;break;
    case 20:cfg.saver=!cfg.saver;changed=true;break;
    case 21:cfg.game=filename(windowText(gameEdit));cfg.keepPlaying=filename(windowText(ruleEdit));changed=true;break;
    case 22:cfg.showMedia=!cfg.showMedia;changed=true;break;
    case 23:
        cfg.notificationAccess=!cfg.notificationAccess;
        if(services) {
            if(cfg.notificationAccess)services->requestNotifications();
            else services->stopNotifications();
        }
        changed=true;break;
    case 24:launchTarget(L"ms-settings:notifications");return;
    case 25:cfg.showMetrics=!cfg.showMetrics;changed=true;break;
    case 26:taskbar(false,true);return;
    case 27:taskbar(true);return;
    case 28:cfg.hideTaskbar=!cfg.hideTaskbar;changed=true;taskbar(cfg.hideTaskbar);break;
    case 29:launchTarget(dataPath().wstring());return;
    case 30:PostMessageW(bar,WM_CLOSE,0,0);return;
    case 31:cfg.showNotifications=!cfg.showNotifications;changed=true;break;
    case 32:cfg.clockWidget=!cfg.clockWidget;changed=true;break;
    case 33:cfg.statsWidget=!cfg.statsWidget;changed=true;break;
    case 34:cfg.weatherWidget=!cfg.weatherWidget;changed=true;break;
    case 35:cfg.widgetTransparent=!cfg.widgetTransparent;changed=true;break;
    case 36:case 37:case 38:case 39:cfg.widgetCorner=id-36;changed=true;break;
    case 40:case 41:cfg.widgetOpacity=std::clamp(cfg.widgetOpacity+(id==40?-10:10),35,100);changed=true;break;
    case 42:
        cfg.city=windowText(cityEdit).substr(0,80);
        if(!cfg.city.empty()&&!cfg.weatherBar&&!cfg.weatherWidget)cfg.weatherBar=true;
        if(weather)weather->update(cfg.city,true);
        changed=true;break;
    case 43:cfg.weatherBar=!cfg.weatherBar;changed=true;break;
    case 44:launchTarget(L"https://open-meteo.com/");return;
    case 45:launchTarget(L"https://open-meteo.com/en/licence");return;
    case 46:
        if(cfg.persistNotices&&MessageBoxW(tool,L"保存した通知履歴を削除しますか？",L"永続履歴",MB_OKCANCEL|MB_ICONQUESTION)!=IDOK)return;
        cfg.persistNotices=!cfg.persistNotices;
        if(services)services->persistHistory(cfg.persistNotices);
        changed=true;break;
    case 47:cfg.uiScale=cfg.uiScale>=120?90:cfg.uiScale+10;changed=true;break;
    case 48:cfg.corner=cfg.corner>=28?16:cfg.corner+3;changed=true;break;
    case 49:cfg.spacing=cfg.spacing>=16?6:cfg.spacing+2;changed=true;break;
    case 50:beginToolFade(recolorFade);cfg.surfaceOpacity=cfg.surfaceOpacity>=97?80:cfg.surfaceOpacity+5;material();changed=true;break;
    case 51:cfg.tint=(cfg.tint+1)%4;changed=true;break;
    case 63:cfg.showAdditionalClocks=!cfg.showAdditionalClocks;changed=true;break;
    case 64:cfg.showTrayApps=!cfg.showTrayApps;syncTrayApps();changed=true;break;
    case 53:case 54:galleryPage+=id==53?-1:1;galleryChoice=-1;buildTool();return;
    case 55:{
        auto at=galleryChoice;
        if(at<0||static_cast<size_t>(at)>=galleryDisplayed.size())return;
        auto path=galleryDisplayed[at];
        if(!std::erase(cfg.favorites,path))cfg.favorites.push_back(std::move(path));
        changed=true;break;
    }
    case 58:
        beginToolFade(recolorFade);
        cfg.wallAccent=!cfg.wallAccent;
        if(cfg.wallAccent)refreshWallpaperTint();
        material();changed=true;break;
    case 56:
        if(galleryChoice>=0&&static_cast<size_t>(galleryChoice)<galleryDisplayed.size())
            applyWallpaper(std::wstring(galleryDisplayed[galleryChoice]),tool);
        return;
    case 52:
        if(cfg.face==L"Segoe UI")cfg.face=L"Yu Gothic UI";
        else if(cfg.face==L"Yu Gothic UI")cfg.face=L"Meiryo UI";
        else cfg.face=L"Segoe UI";
        changed=true;break;
    default:return;
    }
    if(changed){
        if(id==63||effects.clocks)updateCalendarClocks();
        dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);
        measureBar();refreshWindows();policy();updateWidgets();
        if(weather&&(cfg.weatherBar||cfg.weatherWidget))weather->update(cfg.city);
        // display() also rebuilds the tool window and reserves the work area.
        if(id==47||id==52||effects.display){display();layoutSettings();}
        else{
            if(effects.reserve)reserve();
            if(rebuild)buildTool();
        }
    }
}
void App::galleryGrid() {
    if(!tool)return;
    auto ordered=cfg.gallery;
    const auto favorite=[&](const auto& path){return std::find(cfg.favorites.begin(),cfg.favorites.end(),path)!=cfg.favorites.end();};
    std::stable_sort(ordered.begin(),ordered.end(),[&](const auto& a,const auto& b){return favorite(a)>favorite(b);});
    galleryPage=std::clamp(galleryPage,0,std::max(0,(static_cast<int>(ordered.size())-1)/galleryPageSize));
    const auto first=static_cast<size_t>(galleryPage)*galleryPageSize;
    const auto last=std::min(first+galleryPageSize,ordered.size());
    galleryDisplayed.assign(ordered.begin()+first,ordered.begin()+last);
    if(galleryChoice<0||static_cast<size_t>(galleryChoice)>=galleryDisplayed.size()){
        galleryChoice=-1;
        for(size_t i=0;i<galleryDisplayed.size();++i){
            if(cfg.video==galleryDisplayed[i]||cfg.image==galleryDisplayed[i]){galleryChoice=static_cast<int>(i);break;}
        }
    }
    for(size_t i=0;i<galleryDisplayed.size();++i){
        const auto& path=galleryDisplayed[i];
        auto name=filename(path);
        if(favorite(path))name=L"★ "+name;
        auto card=button(settingsBody.window,name.c_str(),setting+100+static_cast<int>(i),0,0,1);
        galleryButtons.push_back(card);
        if(thumbs)thumbs->request(path);
    }
}
void App::refreshGalleryIcons() {
    for(auto card:galleryButtons)InvalidateRect(card,nullptr,FALSE);
}
void App::drawTool(HDC dc,RECT rect) {
    const auto& c=palette();
    ui::fill(dc,rect,c.base);
    if(toolType!=Tool::settings){
        const bool grid=toolType==Tool::apps;
        const int fieldTop=p(grid?gridSearchTop:13);
        if(grid){
            const auto title=gridFolders.empty()?L"アプリ一覧":gridFolders.back().item.name.c_str();
            surfaceText(dc,title,{p(gridFolders.empty()?gridInset:58),p(12),rect.right-p(64),p(52)},heading,c.text);
        }
        const auto fieldRight=rect.right-p(grid?gridInset:56);
        const bool active=grid&&GetFocus()==find;
        ui::card(dc,{p(grid?gridInset:18),fieldTop,fieldRight,fieldTop+p(grid?46:51)},p(ui::cardRadius),c.card,active?c.focus:c.line);
        ui::icon(dc,Glyph::search,symbolAt(p(32),fieldTop+p(grid?13:15),p(21)),c.accent);
        if(!grid){
            auto headingText=latestSearch.empty()?(recentApps.empty()?L"アプリケーション":L"最近使ったアプリ"):L"検索結果";
            surfaceText(dc,headingText,{p(23),p(69),rect.right-p(21),p(90)},smallFont,c.quiet);
        }
        if(results.empty()){
            const int y=height(rect)/2-p(40);
            ui::icon(dc,grid?Glyph::apps:Glyph::search,symbolAt((width(rect)-p(38))/2,y,p(38)),c.accent);
            const auto empty=!indexReady||(!grid&&filePending)?L"検索しています…":L"一致する項目がありません";
            ui::label(dc,empty,{p(24),y+p(49),rect.right-p(24),y+p(78)},bold,c.text,DT_VCENTER|DT_SINGLELINE|DT_CENTER);
        }
        ui::fill(dc,{p(20),rect.bottom-p(42),rect.right-p(20),rect.bottom-p(41)},c.line);
        if(!grid)surfaceText(dc,fileUnavailable?L"Windows のファイル索引を利用できません":L"↑ ↓  選択     Enter  開く     Esc  閉じる",
            {p(23),rect.bottom-p(36),rect.right-p(24),rect.bottom-p(10)},smallFont,c.quiet);
        ui::card(dc,rect,p(23),CLR_INVALID,c.line);
        return;
    }
    const int sidebar=p(settingsSidebar);
    ui::fill(dc,{0,0,sidebar,rect.bottom},c.sidebar);
    ui::fill(dc,{sidebar,p(1),sidebar+1,rect.bottom-p(1)},c.line);
    ui::icon(dc,Glyph::settings,symbolAt(p(17),p(19),p(22)),c.accent);
    surfaceText(dc,L"設定",{p(49),p(10),sidebar-p(13),p(48)},heading,c.text);
    drawSettingsEdit(dc,find,c);
    surfaceText(dc,pages[page],{sidebar+p(23),p(19),rect.right-p(51),p(59)},hero,c.text);
    const std::array<const wchar_t*,14> descriptions{
        L"設定を保存、復元、初期化します。",L"表面の素材と表示の密度を調整します。",L"カプセルに表示する情報を整理します。",
        L"表示方法とピン留めを管理します。",L"静止画・動画と再生ルールを選びます。",L"時計、天気、監視をデスクトップに配置します。",
        L"再生中の情報をカプセルで表示します。",L"アクセス許可と履歴を管理します。",L"予報を表示する場所を選びます。",
        L"システムの使用状況を表示します。",L"キーボードでの操作を確認します。",L"描画と再生の設定を確認します。",
        L"標準タスクバーの表示と復旧手順です。",L"このビルドの情報を表示します。"};
    surfaceText(dc,descriptions[page],{sidebar+p(23),p(61),rect.right-p(28),p(83)},smallFont,c.quiet);
    ui::fill(dc,{sidebar+p(23),p(91),rect.right-p(24),p(91)+1},c.line);
    ui::card(dc,rect,p(23),CLR_INVALID,c.line);
}
