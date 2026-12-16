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
    if (panel!=Panel::closed)setPanel(Panel::closed);
    toolType=type;
    if(!tool)tool=window(panelClass,type==Tool::settings?L"DesktopExtension 設定":L"DesktopExtension ランチャー",
        WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_CLIPCHILDREN,WS_EX_APPWINDOW,p(780),p(655));
    if(!tool)return;
    SetWindowTextW(tool,type==Tool::settings?L"DesktopExtension 設定":type==Tool::search?L"DesktopExtension 検索":L"DesktopExtension アプリ一覧");
    const int w=p(type==Tool::search?620:780),h=p(type==Tool::search?482:655);
    SetWindowPos(tool,HWND_TOP,screen.rcWork.left+(width(screen.rcWork)-w)/2,screen.rcWork.top+(height(screen.rcWork)-h)/2,
        w,h,SWP_SHOWWINDOW);
    buildTool();
    SetForegroundWindow(tool);
    if(find)SetFocus(find);
}
void App::buildTool() {
    if(!tool)return;
    for(auto ctrl:toolChildren)DestroyWindow(ctrl);
    toolChildren.clear();find=nullptr;toolList=nullptr;gameEdit=nullptr;ruleEdit=nullptr;cityEdit=nullptr;
    if(appIcons){ImageList_Destroy(appIcons);appIcons=nullptr;}
    if(toolType==Tool::settings)buildSettings();
    else {
        const bool grid=toolType==Tool::apps;
        find=child(tool,L"EDIT",L"",setting+90,24,95,grid?710:550,29,WS_TABSTOP|ES_AUTOHSCROLL|WS_BORDER);
        SendMessageW(find,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"アプリまたは Windows 設定を検索"));
        toolChildren.push_back(find);
        toolList=child(tool,WC_LISTVIEWW,L"検索結果",setting+91,24,137,grid?710:550,grid?441:264,
            WS_TABSTOP|LVS_SINGLESEL|LVS_SHOWSELALWAYS|LVS_SHAREIMAGELISTS|(grid?LVS_ICON:LVS_REPORT|LVS_NOCOLUMNHEADER));
        toolChildren.push_back(toolList);
        ListView_SetExtendedListViewStyle(toolList,LVS_EX_DOUBLEBUFFER|LVS_EX_FULLROWSELECT);
        ListView_SetBkColor(toolList,palette().card);ListView_SetTextBkColor(toolList,palette().card);ListView_SetTextColor(toolList,palette().text);
        if(!grid) {
            LVCOLUMNW column{};column.mask=LVCF_WIDTH;column.cx=p(522);
            ListView_InsertColumn(toolList,0,&column);
        } else ListView_SetIconSpacing(toolList,p(139),p(81));
        appIcons=ImageList_Create(p(grid?39:21),p(grid?39:21),ILC_COLOR32|ILC_MASK,16,16);
        ListView_SetImageList(toolList,appIcons,grid?LVSIL_NORMAL:LVSIL_SMALL);
        indexApps();fillResults();
    }
    InvalidateRect(tool,nullptr,TRUE);
}
void App::fillResults() {
    if(!toolList||!index)return;
    std::vector<AppItem> entries;
    bool ready=false;
    {std::lock_guard lock(index->mutex);entries=index->apps;ready=index->ready;}
    const std::array<AppItem,5> settings{
        AppItem{L"Windows の設定",L"ms-settings:"},AppItem{L"サウンドの設定",L"ms-settings:sound"},
        AppItem{L"通知の設定",L"ms-settings:notifications"},AppItem{L"Wi-Fi の設定",L"ms-settings:network-wifi"},
        AppItem{L"ディスプレイの設定",L"ms-settings:display"}};
    if(ready&&toolType==Tool::search)entries.insert(entries.end(),settings.begin(),settings.end());
    auto name=windowText(find);
    auto contains=[&](const std::wstring& text){return name.empty()||FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,
        FIND_FROMSTART|NORM_IGNORECASE,text.c_str(),static_cast<int>(text.size()),name.c_str(),static_cast<int>(name.size()),
        nullptr,nullptr,nullptr,0)>=0;};
    SendMessageW(toolList,WM_SETREDRAW,FALSE,0);
    ListView_DeleteAllItems(toolList);if(appIcons)ImageList_RemoveAll(appIcons);
    results.clear();
    for(auto& item:entries){
        if(!contains(item.name))continue;
        int next=static_cast<int>(results.size());
        auto image=icon(item.target);
        LVITEMW row{};row.iItem=next;row.mask=LVIF_TEXT;row.pszText=item.name.data();
        if(image&&appIcons){row.mask|=LVIF_IMAGE;row.iImage=ImageList_AddIcon(appIcons,image);}
        if(ListView_InsertItem(toolList,&row)>=0)results.push_back(std::move(item));
        if(results.size()>=160)break;
    }
    if(!results.empty())ListView_SetItemState(toolList,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    SendMessageW(toolList,WM_SETREDRAW,TRUE,0);InvalidateRect(tool,nullptr,TRUE);
    if(ready)log(L"Launcher index visible results="+std::to_wstring(results.size()));
}
void App::openResult() {
    if(!toolList)return;
    const int at=ListView_GetNextItem(toolList,-1,LVNI_SELECTED);
    if(at<0||static_cast<size_t>(at)>=results.size())return;
    launchTarget(results[at].target);DestroyWindow(tool);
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
        auto ctrl=child(tool,L"EDIT",value,id,x,y,w,30,WS_TABSTOP|WS_BORDER|ES_AUTOHSCROLL);
        toolChildren.push_back(ctrl);return ctrl;
    };
    find=edit(L"",setting+90,16,55,159);
    SendMessageW(find,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"設定を検索"));
    for(size_t i=0;i<pages.size();++i)add(pages[i],nav+static_cast<int>(i),13,96+static_cast<int>(i)*35,165);
    switch(page){
    case 0:
        label(L"Windows のデスクトップを拡張します。",222,128,500,42);
        add(L"アプリ検索",setting+1,222,171,134);add(L"アプリ一覧",setting+2,365,171,134);
        add(L"設定をエクスポート",setting+3,222,237,187);add(L"設定をインポート",setting+4,418,237,187);
        add(L"機能と外観を初期化",setting+5,222,290,187);
        break;
    case 1:
        label(L"マテリアル",222,127,410,28);
        add(cfg.glass?L"●   ガラス":L"ガラス",setting+6,222,157,172);
        add(cfg.glass?L"ソフト半透明":L"●   ソフト半透明",setting+7,405,157,172);
        label(L"配色",222,217,410,28);
        add(cfg.light?L"●   ライト":L"ライト",setting+8,222,246,172);
        add(cfg.light?L"ダーク":L"●   ダーク",setting+9,405,246,172);
        add(cfg.reduceMotion?L"動きの抑制を解除":L"動きを抑制",setting+10,222,313,172);
        break;
    case 2:
        label(L"上端の作業領域",222,127,450,28);
        add(cfg.reserveTop?L"領域の確保を解除":L"領域を確保",setting+11,222,153,190);
        label(L"モジュール",222,212,450,28);
        toolList=child(tool,L"LISTBOX",L"モジュール順",setting+92,222,242,271,218,
            WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT);toolChildren.push_back(toolList);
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
        toolList=child(tool,L"LISTBOX",L"壁紙ギャラリー",setting+93,222,202,461,125,WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT);
        toolChildren.push_back(toolList);
        for(auto& path:cfg.gallery){
            auto title=(isVideo(path)?L"動画    ":L"画像    ")+filename(path);
            SendMessageW(toolList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(title.c_str()));
        }
        label(L"全画面で停止する実行ファイル名",222,348,462,28);
        gameEdit=edit(cfg.game.c_str(),setting+94,222,377,265);
        label(L"全画面でも再生を続ける実行ファイル名",222,414,462,28);
        ruleEdit=edit(cfg.keepPlaying.c_str(),setting+95,222,442,265);
        add(L"ルールを保存",setting+21,505,440,163);
        label(status.c_str(),222,502,461,56);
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
        label(L"標準バナーは Windows の通知設定からアプリごとに変更できます。",222,319,462,65);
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
        label(L"DesktopExtension  v0.1.0-alpha.1\r\nWindows 11 x64",222,129,461,75);
        break;
    }
}
void App::settingsCommand(int id,int event) {
    if(id==90&&event==EN_CHANGE){SetTimer(bar,searchTimer,125,nullptr);return;}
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
    default:return;
    }
    if(changed){
        dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);
        measureBar();refreshWindows();policy();updateWidgets();
        if(weather&&(cfg.weatherBar||cfg.weatherWidget))weather->update(cfg.city);
        if(rebuild)buildTool();
    }
}
void App::drawTool(HDC dc,RECT rect) {
    const auto& c=palette();
    fill(dc,rect,c.base);
    if(toolType!=Tool::settings){
        drawText(dc,toolType==Tool::search?L"アプリ検索":L"アプリ一覧",{p(24),p(22),rect.right-p(24),p(73)},heading,c.text,DT_SINGLELINE|DT_VCENTER);
        if(results.empty())drawText(dc,L"アプリが見つからないか、一覧を読み込み中です。",{p(24),rect.bottom-p(25),rect.right-p(24),rect.bottom},smallFont,c.quiet,DT_SINGLELINE);
        return;
    }
    fill(dc,{0,0,p(188),rect.bottom},c.sidebar);
    fill(dc,{p(188),0,p(189),rect.bottom},c.line);
    drawText(dc,L"設定",{p(19),p(15),p(168),p(44)},bold,c.accent,DT_VCENTER|DT_SINGLELINE);
    drawText(dc,pages[page],{p(222),p(25),rect.right-p(22),p(79)},heading,c.text,DT_VCENTER|DT_SINGLELINE);
    fill(dc,{p(222),p(88),rect.right-p(31),p(89)},c.line);
}
