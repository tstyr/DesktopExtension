void App::indexApps() {
    if(searchIndexStarted)return;
    searchIndexStarted=true;
    index=std::make_shared<Index>();
    index->owner=bar;
    std::thread([state=index] {
        try {
            winrt::init_apartment();
            auto apps=installedApps();
            {
                std::lock_guard guard(state->mutex);
                state->apps=std::move(apps);state->ready=true;
                if(state->owner)PostMessageW(state->owner,appsReady,0,0);
            }
            winrt::uninit_apartment();
        } catch (...) {
            std::lock_guard guard(state->mutex);
            state->ready=true;
            if(state->owner)PostMessageW(state->owner,appsReady,0,0);
        }
    }).detach();
}
void App::showTool(Tool type) {
    if(panel!=Panel::closed)setPanel(Panel::closed);
    bool fresh=tool==nullptr;
    toolType=type;
    if(!tool)tool=window(panelClass,L"DesktopExtension",WS_POPUP|WS_SYSMENU|WS_CLIPCHILDREN,
        WS_EX_APPWINDOW|WS_EX_LAYERED,p(780),p(649));
    if(!tool)return;
    toolClosing=false;latestSearch.clear();gridPage=0;
    SetWindowTextW(tool,type==Tool::settings?L"DesktopExtension 設定":type==Tool::search?
        L"DesktopExtension 検索":L"DesktopExtension アプリ一覧");
    const int w=std::min(p(type==Tool::search?668:780),width(screen.rcWork)-p(24));
    const int h=std::min(p(type==Tool::search?488:650),height(screen.rcWork)-p(24));
    const int x=screen.rcWork.left+(width(screen.rcWork)-w)/2;
    const int y=screen.rcWork.top+(height(screen.rcWork)-h)/(type==Tool::search?3:2);
    toolFinal={x,y,x+w,y+h}; crop(tool,w,h,p(23));
    BOOL animations=TRUE; SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    if(fresh&&animations&&!cfg.reduceMotion){
        toolStart=ticks();
        SetLayeredWindowAttributes(tool,0,40,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y+p(12),w,h,SWP_SHOWWINDOW);
        SetTimer(bar,toolTimer,10,nullptr);
    }else{
        toolStart=0;
        SetLayeredWindowAttributes(tool,0,255,LWA_ALPHA);
        SetWindowPos(tool,HWND_TOP,x,y,w,h,SWP_SHOWWINDOW);
    }
    buildTool();SetForegroundWindow(tool);
    if(find)SetFocus(find);
}
void App::closeTool() {
    if(!tool||toolClosing)return;
    BOOL animations=TRUE;SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    if(toolType==Tool::settings||!animations||cfg.reduceMotion){DestroyWindow(tool);return;}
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
void App::buildTool() {
    if(!tool)return;
    for(auto ctrl:toolChildren)DestroyWindow(ctrl);
    KillTimer(bar,gridIconTimer);
    toolChildren.clear();find=nullptr;toolList=nullptr;gameEdit=nullptr;ruleEdit=nullptr;cityEdit=nullptr;
    if(appIcons){ImageList_Destroy(appIcons);appIcons=nullptr;}
    galleryButtons.clear();
    RECT area{};GetClientRect(tool,&area);
    const int w=MulDiv(width(area),96,static_cast<int>(dpi)),h=MulDiv(height(area),96,static_cast<int>(dpi));
    toolChildren.push_back(button(tool,L"閉じる",setting+98,w-50,11,34,33));
    if(toolType==Tool::settings)buildSettings();
    else {
        const bool grid=toolType==Tool::apps;
        const int rowY=grid?60:19;
        find=child(tool,L"EDIT",L"",setting+90,62,rowY+8,w-126,32,WS_TABSTOP|ES_AUTOHSCROLL);
        SendMessageW(find,WM_SETFONT,reinterpret_cast<WPARAM>(grid?font:heading),FALSE);
        SendMessageW(find,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(grid?L"アプリを検索":L"アプリ・ファイル・設定を検索"));
        toolChildren.push_back(find);
        const int listY=grid?115:92;
        if(grid) {
            toolList=child(tool,WC_LISTVIEWW,L"インストール済みアプリ",setting+91,20,listY,w-40,h-listY-47,
                WS_TABSTOP|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_SHAREIMAGELISTS|LVS_ICON|LVS_ALIGNTOP|LVS_AUTOARRANGE);
            ListView_SetExtendedListViewStyle(toolList,LVS_EX_DOUBLEBUFFER);
            ListView_SetBkColor(toolList,palette().base);
            ListView_SetTextBkColor(toolList,palette().base);
            ListView_SetTextColor(toolList,palette().text);
            ListView_SetIconSpacing(toolList,p(122),p(101));
            appIcons=ImageList_Create(p(48),p(48),ILC_COLOR32|ILC_MASK,16,16);
            ListView_SetImageList(toolList,appIcons,LVSIL_NORMAL);
            toolChildren.push_back(button(tool,L"前へ",setting+96,w-228,h-39,55,28));
            toolChildren.push_back(button(tool,L"1",setting+97,w-169,h-39,70,28));
            toolChildren.push_back(button(tool,L"次へ",setting+99,w-95,h-39,58,28));
            EnableWindow(GetDlgItem(tool,setting+97),FALSE);
        }else{
            toolList=child(tool,L"LISTBOX",L"検索結果",setting+91,18,listY,w-36,h-listY-52,
                WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);
            SetWindowSubclass(toolList,scrollSkin,0,0);
            SendMessageW(toolList,LB_SETITEMHEIGHT,0,p(52));
        }
        toolChildren.push_back(toolList);
        indexApps();fillResults();
    }
    InvalidateRect(tool,nullptr,TRUE);
}
void App::requestFiles(const std::wstring& input) {
    if(!async)return;
    bool start=false;
    {
        std::lock_guard lock(async->mutex);
        ++async->generation;
        async->pendingQuery=toolType==Tool::search&&input.size()>=2?input:std::wstring{};
        async->files={};
        filePending=!async->pendingQuery.empty();fileUnavailable=false;
        if(filePending&&!async->fileRunning){async->fileRunning=true;start=true;}
    }
    if(!start)return;
    std::thread([state=async] {
        try{
            winrt::init_apartment();
            for(;;){
                std::wstring query;unsigned long long generation{};
                {
                    std::lock_guard lock(state->mutex);
                    if(!state->owner||state->pendingQuery.empty()){state->fileRunning=false;break;}
                    query=std::exchange(state->pendingQuery,{});generation=state->generation;
                }
                auto result=searchFiles(std::move(query));
                {
                    std::lock_guard lock(state->mutex);
                    if(state->owner&&state->generation==generation){
                        state->files=std::move(result);
                        state->fileComplete=generation;
                        PostMessageW(state->owner,filesReady,0,0);
                    }
                }
            }
            winrt::uninit_apartment();
        }catch(...){
            std::lock_guard lock(state->mutex);state->fileRunning=false;state->files.status=E_FAIL;
            state->fileComplete=state->generation;
            if(state->owner)PostMessageW(state->owner,filesReady,0,0);
        }
    }).detach();
}
void App::fillResults() {
    if(!toolList||!index)return;
    std::vector<AppItem> entries;
    {std::lock_guard lock(index->mutex);entries=index->apps;indexReady=index->ready;}
    const bool search=toolType==Tool::search;
    const auto query=windowText(find);
    if(query!=latestSearch){latestSearch=query;gridPage=0;requestFiles(query);}
    const std::array<AppItem,6> settings{
        AppItem{L"Windows の設定",L"ms-settings:",AppKind::settings},AppItem{L"サウンドの設定",L"ms-settings:sound",AppKind::settings},
        AppItem{L"通知の設定",L"ms-settings:notifications",AppKind::settings},AppItem{L"Wi-Fi の設定",L"ms-settings:network-wifi",AppKind::settings},
        AppItem{L"ディスプレイの設定",L"ms-settings:display",AppKind::settings},AppItem{L"Bluetooth の設定",L"ms-settings:bluetooth",AppKind::settings}};
    const auto contains=[&](const std::wstring& text){
        return query.empty()||FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,text.c_str(),
            static_cast<int>(text.size()),query.c_str(),static_cast<int>(query.size()),nullptr,nullptr,nullptr,0)>=0;
    };
    results.clear();
    if(search&&query.empty()&&!recentApps.empty())results=recentApps;
    else{
        for(auto& item:entries){
            if(contains(item.name))results.push_back(std::move(item));
            if(search&&results.size()>=(query.empty()?8u:24u))break;
        }
    }
    if(search&&!query.empty()){
        for(auto& item:settings)if(contains(item.name))results.push_back(item);
        if(async&&query.size()>=2){
            std::lock_guard lock(async->mutex);
            filePending=async->fileComplete!=async->generation;
            fileUnavailable=!filePending&&FAILED(async->files.status);
            if(!filePending)for(auto& match:async->files.items)results.push_back({match.name,match.path,AppKind::file});
        }
    }
    if(!search){
        const int available=static_cast<int>(results.size());
        gridPage=std::clamp(gridPage,0,std::max(0,(available-1)/24));
        const auto first=static_cast<size_t>(gridPage)*24;
        const auto last=std::min(first+24,results.size());
        results=std::vector<AppItem>(results.begin()+first,results.begin()+last);
        SetDlgItemTextW(tool,setting+97,(std::to_wstring(gridPage+1)+L" / "+std::to_wstring(std::max(1,(available+23)/24))).c_str());
        EnableWindow(GetDlgItem(tool,setting+96),gridPage>0);
        EnableWindow(GetDlgItem(tool,setting+99),last<static_cast<size_t>(available));
    }
    SendMessageW(toolList,WM_SETREDRAW,FALSE,0);
    if(search){
        SendMessageW(toolList,LB_RESETCONTENT,0,0);
        for(auto& item:results)SendMessageW(toolList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(item.name.c_str()));
        if(!results.empty())SendMessageW(toolList,LB_SETCURSEL,0,0);
        ShowWindow(toolList,results.empty()?SW_HIDE:SW_SHOWNA);
    }else{
        ListView_DeleteAllItems(toolList);if(appIcons)ImageList_RemoveAll(appIcons);
        const auto initial=LoadIconW(instance(),MAKEINTRESOURCEW(101));
        for(size_t i=0;i<results.size();++i){
            auto& item=results[i];
            LVITEMW row{};row.iItem=static_cast<int>(i);row.mask=LVIF_TEXT|LVIF_IMAGE;row.pszText=item.name.data();
            row.iImage=appIcons?ImageList_AddIcon(appIcons,initial):-1;
            ListView_InsertItem(toolList,&row);
        }
        ShowScrollBar(toolList,SB_VERT,FALSE);
        gridImageNext=0;if(!results.empty())SetTimer(bar,gridIconTimer,30,nullptr);
    }
    SendMessageW(toolList,WM_SETREDRAW,TRUE,0);InvalidateRect(toolList,nullptr,FALSE);InvalidateRect(tool,nullptr,FALSE);
}
void App::loadGridImages() {
    if(!tool||toolType!=Tool::apps||!appIcons||!toolList||static_cast<size_t>(gridImageNext)>=results.size()){
        KillTimer(bar,gridIconTimer);return;
    }
    const auto at=gridImageNext++;
    if(auto image=icon(results[at].target)){
        ImageList_ReplaceIcon(appIcons,at,image);
        ListView_RedrawItems(toolList,at,at);
    }
}
void App::openResult() {
    if(!toolList)return;
    const auto at=toolType==Tool::search?SendMessageW(toolList,LB_GETCURSEL,0,0):ListView_GetNextItem(toolList,-1,LVNI_SELECTED);
    if(at<0||static_cast<size_t>(at)>=results.size())return;
    const auto item=results[at];
    if(item.kind==AppKind::application){
        std::erase_if(recentApps,[&](const auto& prior){return equal(prior.target,item.target);});
        recentApps.insert(recentApps.begin(),item);
        if(recentApps.size()>8)recentApps.pop_back();
    }
    launchTarget(item.target);closeTool();
}
void App::buildSettings() {
    auto add=[&](const wchar_t* title,int id,int x,int y,int w) {
        auto hwnd=button(tool,title,id,x,y,w);
        toolChildren.push_back(hwnd);return hwnd;
    };
    auto label=[&](const wchar_t* title,int x,int y,int w,int h) {
        auto hwnd=child(tool,L"STATIC",title,0,x,y,w,h,SS_LEFT);
        toolChildren.push_back(hwnd);return hwnd;
    };
    auto edit=[&](const wchar_t* value,int id,int x,int y,int w) {
        auto ctrl=child(tool,L"EDIT",value,id,x,y,w,30,WS_TABSTOP|ES_AUTOHSCROLL);
        toolChildren.push_back(ctrl);return ctrl;
    };
    find=edit(L"",setting+90,39,56,128);
    SendMessageW(find,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"設定を検索"));
    for(size_t i=0;i<pages.size();++i)add(pages[i],nav+static_cast<int>(i),12,100+static_cast<int>(i)*35,169);
    switch(page){
    case 0:
        label(L"Windows のデスクトップを拡張します。",222,128,500,42);
        add(L"アプリ検索",setting+1,222,171,134);add(L"アプリ一覧",setting+2,365,171,134);
        add(L"設定をエクスポート",setting+3,222,237,187);add(L"設定をインポート",setting+4,418,237,187);
        add(L"機能と外観を初期化",setting+5,222,290,187);
        break;
    case 1:{
        label(L"素材",222,105,400,23);
        const auto materialButton=[&](const wchar_t* value,int id,int x){
            auto handle=button(tool,value,setting+id,x,130,228,76);
            toolChildren.push_back(handle);
        };
        materialButton(L"ガラス",6,222);materialButton(L"ソフト半透明",7,461);
        label(L"配色",222,219,400,23);
        add(cfg.light?L"✓  ライト":L"ライト",setting+8,222,245,228);
        add(cfg.light?L"ダーク":L"✓  ダーク",setting+9,461,245,228);
        auto link=button(tool,cfg.wallAccent?L"壁紙の色と連動を解除":L"壁紙の色と連動",setting+58,222,294,467,40);
        auto motionButton=button(tool,cfg.reduceMotion?L"動きを抑制を解除":L"動きを抑制",setting+10,222,341,467,40);
        toolChildren.push_back(link);toolChildren.push_back(motionButton);
        label(L"外観の調整",222,397,400,23);
        const auto sliderRow=[&](const wchar_t* name,int id,int y,int low,int high,int current,const wchar_t* unit){
            label(name,234,y+9,119,27);
            auto control=child(tool,TRACKBAR_CLASSW,name,setting+id,355,y+4,258,28,WS_TABSTOP|TBS_NOTICKS);
            toolChildren.push_back(control);SetWindowSubclass(control,sliderSkin,0,reinterpret_cast<DWORD_PTR>(this));
            SendMessageW(control,TBM_SETRANGE,TRUE,MAKELPARAM(low,high));SendMessageW(control,TBM_SETPOS,TRUE,current);
            auto display=std::to_wstring(current)+unit;
            toolChildren.push_back(child(tool,L"STATIC",display.c_str(),setting+id+10,626,y+8,57,26,SS_LEFT));
        };
        sliderRow(L"角丸",60,426,16,32,cfg.corner,L" DIP");
        sliderRow(L"余白",61,469,6,16,cfg.spacing,L" DIP");
        sliderRow(L"半透明",62,512,75,100,cfg.surfaceOpacity,L"%");
        add((L"倍率  "+std::to_wstring(cfg.uiScale)+L"%").c_str(),setting+47,222,561,135);
        const std::array<const wchar_t*,4> colors{L"ミント",L"青磁",L"アンバー",L"アイリス"};
        add(colors[cfg.tint],setting+51,367,561,128);
        add(cfg.face.c_str(),setting+52,505,561,184);
        break;
    }
    case 2:
        label(L"上端の作業領域",222,127,450,28);
        add(cfg.reserveTop?L"領域の確保を解除":L"領域を確保",setting+11,222,153,190);
        label(L"モジュール",222,212,450,28);
        toolList=child(tool,L"LISTBOX",L"モジュール順",setting+92,222,242,271,218,
            WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);toolChildren.push_back(toolList);
        for(auto id:cfg.modules)SendMessageW(toolList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(modules[id-1]));
        add(L"上へ",setting+12,507,243,128);add(L"下へ",setting+13,507,285,128);
        add(L"選択項目を非表示",setting+14,507,327,161);add(L"非表示項目を追加",setting+15,507,369,161);
        break;
    case 3:
        label(L"Dock の表示方法",222,125,430,30);
        add(cfg.dockAlways?L"重なりで自動非表示":L"●   重なりで自動非表示",setting+16,222,157,200);
        add(cfg.dockAlways?L"●   常時表示":L"常時表示",setting+17,431,157,160);
        label(L"Dock のアイコンを右クリックすると、ピン留めや移動ができます。",222,224,464,80);
        break;
    case 4:
        label(cfg.saver?L"省電力モードを使用中":L"通常作業中・最大化中も再生し、全画面ゲームでは停止します。",222,110,462,45);
        add(L"壁紙を追加",setting+18,222,151,137);add(L"動画を終了",setting+19,365,151,125);
        add(cfg.saver?L"既定の動画再生":L"省電力モードに変更",setting+20,497,151,185);
        galleryGrid();
        add(L"前のページ",setting+53,222,429,107);add(L"次のページ",setting+54,337,429,107);
        add(L"お気に入り",setting+55,453,429,105);
        add(L"適用",setting+56,567,429,98);
        label(L"全画面で停止する実行ファイル名",222,472,462,28);
        gameEdit=edit(cfg.game.c_str(),setting+94,222,501,265);
        label(L"全画面でも再生を続ける実行ファイル名",222,537,462,28);
        ruleEdit=edit(cfg.keepPlaying.c_str(),setting+95,222,567,265);
        add(L"ルールを保存",setting+21,505,565,163);

        break;
    case 5:
        add(cfg.clockWidget?L"日付・時計を非表示":L"日付・時計を表示",setting+32,222,125,184);
        add(cfg.statsWidget?L"システム情報を非表示":L"システム情報を表示",setting+33,419,125,193);
        add(cfg.weatherWidget?L"天気を非表示":L"天気を表示",setting+34,222,168,184);
        add(cfg.widgetTransparent?L"カード型にする":L"背景透過型にする",setting+35,419,168,193);
        label(L"配置と透明度",222,237,450,30);
        add(L"左下",setting+36,222,271,103);add(L"右下",setting+37,329,271,103);
        add(L"左上",setting+38,436,271,103);add(L"右上",setting+39,543,271,103);
        add(L"透明度を下げる",setting+40,222,326,174);add(L"透明度を上げる",setting+41,407,326,174);
        label((std::to_wstring(cfg.widgetOpacity)+L"%").c_str(),222,378,450,32);
        break;
    case 6:
        add(cfg.showMedia?L"バーのメディアを非表示":L"バーのメディアを表示",setting+22,222,127,214);
        label(L"Windows のシステムメディア制御に対応するアプリを表示します。",222,178,461,80);
        break;
    case 7:
        label(L"Windows が保持する通知をこのパソコン内で表示します。",222,126,461,50);
        add(cfg.notificationAccess?L"通知連携を無効にする":L"通知連携を有効にする",setting+23,222,176,190);
        add(L"Windows の通知設定",setting+24,222,219,190);
        add(cfg.showNotifications?L"バーの通知を非表示":L"バーの通知を表示",setting+31,222,262,190);
        add(cfg.persistNotices?L"永続履歴をオフにする":L"永続履歴を有効にする",setting+46,222,310,202);
        label(L"履歴はこの Windows ユーザーで暗号化されます。\r\n標準バナーは Windows の通知設定で変更できます。",222,371,462,77);
        break;
    case 8:
        label(L"市区町村（Open-Meteo で地名を検索）",222,124,460,28);
        cityEdit=edit(cfg.city.c_str(),setting+96,222,156,255);
        add(L"保存して更新",setting+42,491,154,145);
        add(cfg.weatherBar?L"バーの天気を非表示":L"バーに天気を表示",setting+43,222,206,190);
        add(cfg.weatherWidget?L"ウィジェットの天気を非表示":L"ウィジェットに天気を表示",setting+34,421,206,227);
        label(forecast.current.empty()?(forecast.busy?L"取得中":L"現在の天気は未取得"):(forecast.place+L"    "+forecast.current).c_str(),222,267,460,30);
        if(!forecast.updated.empty()) label((forecast.stale?L"前回の取得  "+forecast.updated:L"観測時刻  "+forecast.updated).c_str(),222,305,460,30);
        add(L"気象データ · Open-Meteo",setting+44,222,365,208);
        add(L"データライセンス",setting+45,439,365,160);
        break;
    case 9:
        add(cfg.showMetrics?L"バーの CPU・RAM を非表示":L"バーに CPU・RAM を表示",setting+25,222,128,235);
        label(L"CPU とメモリの値は Windows から取得します。",222,183,461,72);
        break;
    case 10:
        label(L"アプリ検索     Ctrl + Alt + Space\r\n\r\nタスクバー復旧     Ctrl + Alt + Shift + F12",222,126,461,160);
        break;
    case 11:
        label(L"CPU とメモリの表示は約 1 秒間隔です。動画は停止中のフレーム転送を止めます。",222,129,461,54);
        add(cfg.saver?L"既定の動画再生":L"動画の省電力モードに変更",setting+20,222,199,227);
        break;
    case 12:
        add(L"標準タスクバーを一時表示",setting+26,222,128,220);
        add(L"標準タスクバーを隠す",setting+27,451,128,204);
        add(cfg.hideTaskbar?L"起動時の非表示を解除":L"起動時に標準タスクバーを隠す",setting+28,222,179,251);
        add(L"診断フォルダーを開く",setting+29,222,232,219);add(L"DesktopExtension を終了",setting+30,222,285,224);
        label(L"緊急復旧    Ctrl + Alt + Shift + F12",222,345,461,48);
        break;
    case 13:
        label(L"DesktopExtension  v0.1.0-alpha.3\r\nWindows 11 x64",222,129,461,75);
        break;
    }
}
void App::settingsCommand(int id,int event) {
    if(id==90&&event==EN_CHANGE){SetTimer(bar,searchTimer,125,nullptr);return;}
    if(id==98&&event==BN_CLICKED){closeTool();return;}
    if(id>=100&&id<106&&event==BN_CLICKED&&toolType==Tool::settings&&page==4){
        const int at=id-100;
        if(static_cast<size_t>(at)<galleryDisplayed.size()){
            if(galleryChoice==at)applyWallpaper(std::wstring(galleryDisplayed[at]));
            else {galleryChoice=at;refreshGalleryIcons();}
        }
        return;
    }
    if(toolType==Tool::apps&&event==BN_CLICKED&&(id==96||id==99)){gridPage+=id==96?-1:1;fillResults();return;}
    if(id==91&&event==LBN_DBLCLK&&toolType==Tool::search){openResult();return;}
    if(id==93&&event==LBN_DBLCLK&&toolList){
        auto at=SendMessageW(toolList,LB_GETCURSEL,0,0);
        if(at>=0&&static_cast<size_t>(at)<cfg.gallery.size())applyWallpaper(std::wstring(cfg.gallery[at]));
        return;
    }
    if(event!=BN_CLICKED)return;
    bool changed=false,rebuild=true;
    switch(id){
    case 1:showTool(Tool::search);return;
    case 2:showTool(Tool::apps);return;
    case 3:{
        auto path=selectFile(tool,L"DesktopExtension 設定\0*.json\0",true);
        if(!path.empty()&&!cfg.exportTo(path))MessageBoxW(tool,L"設定を書き出せませんでした。",L"設定",MB_OK|MB_ICONWARNING);
        return;
    }
    case 4:{
        auto path=selectFile(tool,L"DesktopExtension 設定\0*.json\0");
        if(path.empty())return;
        changed=Config::importFrom(path,cfg);
        if(!changed)MessageBoxW(tool,L"設定ファイルを読み込めませんでした。",L"設定",MB_OK|MB_ICONWARNING);
        else {material();startVideo(cfg.video);if(!cfg.hideTaskbar)taskbar(false);}
        break;
    }
    case 5:
        if(MessageBoxW(tool,L"機能設定と外観を初期化します。壁紙の原本は保持されます。",L"初期化",MB_OKCANCEL|MB_ICONQUESTION)!=IDOK)return;
        cfg=Config{};taskbar(false);startVideo({});material();changed=true;break;
    case 6:case 7:cfg.glass=id==6;material();changed=true;break;
    case 8:case 9:cfg.light=id==8;material();changed=true;break;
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
    case 18:applyWallpaper(selectFile(tool,L"壁紙\0*.jpg;*.jpeg;*.png;*.bmp;*.mp4;*.webm;*.mkv;*.mov;*.wmv;*.m4v;*.avi\0すべて\0*.*\0"));return;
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
    case 26:taskbar(false);return;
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
    case 50:cfg.surfaceOpacity=cfg.surfaceOpacity>=97?80:cfg.surfaceOpacity+5;material();changed=true;break;
    case 51:cfg.tint=(cfg.tint+1)%4;changed=true;break;
    case 53:case 54:galleryPage+=id==53?-1:1;galleryChoice=-1;buildTool();return;
    case 55:{
        auto at=galleryChoice;
        if(at<0||static_cast<size_t>(at)>=galleryDisplayed.size())return;
        auto path=galleryDisplayed[at];
        if(!std::erase(cfg.favorites,path))cfg.favorites.push_back(std::move(path));
        changed=true;break;
    }
    case 58:
        cfg.wallAccent=!cfg.wallAccent;
        if(cfg.wallAccent)refreshWallpaperTint();
        material();changed=true;break;
    case 56:
        if(galleryChoice>=0&&static_cast<size_t>(galleryChoice)<galleryDisplayed.size())
            applyWallpaper(std::wstring(galleryDisplayed[galleryChoice]));
        return;
    case 52:
        if(cfg.face==L"Segoe UI")cfg.face=L"Yu Gothic UI";
        else if(cfg.face==L"Yu Gothic UI")cfg.face=L"Meiryo UI";
        else cfg.face=L"Segoe UI";
        changed=true;break;
    default:return;
    }
    if(changed){
        dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);
        measureBar();refreshWindows();policy();updateWidgets();
        if(weather&&(cfg.weatherBar||cfg.weatherWidget))weather->update(cfg.city);
        if(id==47||id==52){display();showTool(Tool::settings);}
        else if(rebuild)buildTool();
    }
}
void App::galleryGrid() {
    if(!tool)return;
    auto ordered=cfg.gallery;
    const auto favorite=[&](const auto& path){return std::find(cfg.favorites.begin(),cfg.favorites.end(),path)!=cfg.favorites.end();};
    std::stable_sort(ordered.begin(),ordered.end(),[&](const auto& a,const auto& b){return favorite(a)>favorite(b);});
    galleryPage=std::clamp(galleryPage,0,std::max(0,(static_cast<int>(ordered.size())-1)/6));
    const auto first=static_cast<size_t>(galleryPage)*6;
    const auto last=std::min(first+6,ordered.size());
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
        auto card=button(tool,name.c_str(),setting+100+static_cast<int>(i),
            222+static_cast<int>(i%3)*150,201+static_cast<int>(i/3)*108,142,102);
        toolChildren.push_back(card);galleryButtons.push_back(card);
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
        const int fieldTop=p(grid?58:13);
        if(grid)surfaceText(dc,L"アプリ一覧",{p(25),p(14),rect.right-p(60),p(55)},hero,c.text);
        ui::card(dc,{p(18),fieldTop,rect.right-p(grid?20:56),fieldTop+p(51)},p(14),c.card,c.line);
        ui::icon(dc,Glyph::search,symbolAt(p(32),fieldTop+p(15),p(21)),c.accent);
        if(!grid){
            auto headingText=latestSearch.empty()?(recentApps.empty()?L"アプリケーション":L"最近使ったアプリ"):L"検索結果";
            surfaceText(dc,headingText,{p(23),p(69),rect.right-p(21),p(90)},smallFont,c.quiet);
        }
        if(results.empty()){
            const int y=height(rect)/2-p(40);
            ui::icon(dc,grid?Glyph::apps:Glyph::search,symbolAt((width(rect)-p(38))/2,y,p(38)),c.accent);
            const auto empty=!indexReady||filePending?L"検索しています…":L"一致する項目がありません";
            ui::label(dc,empty,{p(24),y+p(49),rect.right-p(24),y+p(78)},bold,c.text,DT_VCENTER|DT_SINGLELINE|DT_CENTER);
        }
        ui::fill(dc,{p(20),rect.bottom-p(42),rect.right-p(20),rect.bottom-p(41)},c.line);
        surfaceText(dc,fileUnavailable&&toolType==Tool::search?L"Windows のファイル索引を利用できません":L"↑ ↓  選択     Enter  開く     Esc  閉じる",
            {p(23),rect.bottom-p(36),rect.right-p(24),rect.bottom-p(10)},smallFont,c.quiet);
        ui::card(dc,rect,p(23),CLR_INVALID,c.line);
        return;
    }
    ui::fill(dc,{0,0,p(192),rect.bottom},c.sidebar);
    ui::fill(dc,{p(192),p(1),p(193),rect.bottom-p(1)},c.line);
    auto mark=LoadIconW(instance(),MAKEINTRESOURCEW(101));
    DrawIconEx(dc,p(17),p(15),mark,p(25),p(25),0,nullptr,DI_NORMAL);
    surfaceText(dc,L"設定",{p(50),p(9),p(177),p(47)},heading,c.text);
    ui::card(dc,{p(14),p(52),p(179),p(88)},p(9),c.card,c.line);
    ui::icon(dc,Glyph::search,symbolAt(p(23),p(62),p(15)),c.quiet);
    ui::icon(dc,pageGlyphs[page],symbolAt(p(222),p(29),p(29)),c.accent);
    surfaceText(dc,pages[page],{p(264),p(15),rect.right-p(61),p(62)},hero,c.text);
    const std::array<const wchar_t*,14> descriptions{
        L"設定を保存、復元、初期化します。",L"表面の素材と表示の密度を調整します。",L"カプセルに表示する情報を整理します。",
        L"表示方法とピン留めを管理します。",L"静止画・動画と再生ルールを選びます。",L"時計、天気、監視をデスクトップに配置します。",
        L"再生中の情報をカプセルで表示します。",L"アクセス許可と履歴を管理します。",L"予報を表示する場所を選びます。",
        L"システムの使用状況を表示します。",L"キーボードでの操作を確認します。",L"描画と再生の設定を確認します。",
        L"標準タスクバーの表示と復旧手順です。",L"このビルドの情報を表示します。"};
    surfaceText(dc,descriptions[page],{p(224),p(62),rect.right-p(33),p(86)},smallFont,c.quiet);
    if(page==1){
        for(int y:{426,469,512})ui::card(dc,{p(222),p(y),p(690),p(y+39)},p(12),c.card,c.line);
    }
    ui::fill(dc,{p(222),p(92),rect.right-p(29),p(93)},c.line);
    if(page==4&&galleryDisplayed.empty()){
        ui::card(dc,{p(222),p(202),p(662),p(419)},p(15),c.card,c.line);
        ui::icon(dc,Glyph::wallpaper,symbolAt(p(425),p(258),p(32)),c.accent);
        ui::label(dc,L"壁紙を追加するとここに表示されます。",{p(224),p(307),p(660),p(344)},
            font,c.quiet,DT_CENTER|DT_SINGLELINE|DT_VCENTER);
    }
    ui::card(dc,rect,p(23),CLR_INVALID,c.line);
}
