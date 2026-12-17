namespace {
constexpr int settingsSidebar = 206;
constexpr int settingsHeader = 97;
constexpr int settingsScrollRail = 14;
constexpr int settingsFieldHeight = 35;
constexpr int settingsFieldPadding = 10;
constexpr int settingsSearchPadding = 28;
constexpr wchar_t settingsSearchCue[] = L"設定を検索";
}

void App::buildSettings() {
    const auto makePane=[&](const wchar_t* title) {
        return CreateWindowExW(WS_EX_CONTROLPARENT,settingsPaneClass,title,
            WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|WS_CLIPCHILDREN,0,0,1,1,tool,nullptr,instance(),this);
    };
    settingsNav.window=makePane(L"カテゴリー");
    settingsBody.window=makePane(L"設定ページ");
    if(!settingsBody.window||!settingsNav.window)return;
    if(page!=settingsBuiltPage)settingsBody.scroll=0;
    settingsBuiltPage=page;
    settingsRows.clear();settingsLinks.clear();
    find=child(tool,L"EDIT",L"",setting+90,40,55,145,30,WS_TABSTOP|ES_AUTOHSCROLL);
    toolChildren.push_back(find);
    SendMessageW(find,EM_SETCUEBANNER,FALSE,reinterpret_cast<LPARAM>(settingsSearchCue));
    if(find)SetWindowSubclass(find,settingsSearchSkin,0,reinterpret_cast<DWORD_PTR>(this));
    for(size_t i=0;i<pages.size();++i)
        settingsLinks.push_back(button(settingsNav.window,pages[i],nav+static_cast<int>(i),0,0,1));

    const auto body=settingsBody.window;
    const auto label=[&](std::wstring_view text,bool muted=false,int id=0) {
        const std::wstring value(text);
        const auto control=child(body,L"STATIC",value.c_str(),id,0,0,1,1,SS_LEFT|SS_NOPREFIX);
        if(control)SetWindowSubclass(control,settingLabelSkin,muted?1:0,reinterpret_cast<DWORD_PTR>(this));
        return control;
    };
    const auto action=[&](std::wstring_view text,int id) {
        const std::wstring value(text);
        return button(body,value.c_str(),setting+id,0,0,1);
    };
    const auto add=[&](int height,SettingsColumns columns,bool grouped,std::initializer_list<HWND> controls) {
        settingsRows.push_back({controls,height,columns,grouped});
    };
    const auto group=[&](const wchar_t* name) {
        add(35,SettingsColumns::single,false,{label(name,true)});
    };
    const auto note=[&](std::wstring_view value,int height=43) {
        add(height,SettingsColumns::single,true,{label(value,true)});
    };
    const auto change=[&](const wchar_t* name,const wchar_t* caption,int id) {
        auto control=action(caption,id);
        SetPropW(control,L"DesktopExtension.SettingCommand",reinterpret_cast<HANDLE>(1));
        add(49,SettingsColumns::action,true,{label(name),control});
    };
    const auto toggle=[&](const wchar_t* name,int id,bool active) {
        const auto caption=std::wstring(name)+(active?L" オン":L" オフ");
        auto control=action(caption,id);
        SetPropW(control,L"DesktopExtension.SettingToggle",reinterpret_cast<HANDLE>(1));
        if(active)SetPropW(control,L"DesktopExtension.SettingOn",reinterpret_cast<HANDLE>(1));
        add(49,SettingsColumns::action,true,{label(name),control});
    };
    const auto edit=[&](const std::wstring& value,int id) {
        return child(body,L"EDIT",value.c_str(),setting+id,0,0,1,1,WS_TABSTOP|ES_AUTOHSCROLL);
    };
    const auto selected=[&](const wchar_t* name,int id,bool active) {
        auto control=action(name,id);
        if(active)SetPropW(control,L"DesktopExtension.SettingSelected",reinterpret_cast<HANDLE>(1));
        return control;
    };
    const auto sliderRow=[&](const wchar_t* name,int id,int low,int high,int value,const wchar_t* unit) {
        auto control=child(body,TRACKBAR_CLASSW,name,setting+id,0,0,1,1,WS_TABSTOP|TBS_NOTICKS);
        SetWindowSubclass(control,sliderSkin,0,reinterpret_cast<DWORD_PTR>(this));
        SendMessageW(control,TBM_SETRANGE,TRUE,MAKELPARAM(low,high));
        SendMessageW(control,TBM_SETPOS,TRUE,value);
        add(48,SettingsColumns::slider,true,{label(name),control,label(std::to_wstring(value)+unit,true,setting+id+10)});
    };
    switch(page){
    case 0:
        group(L"ランチャー");
        change(L"アプリ・ファイル・設定",L"アプリ検索",1);
        change(L"インストール済みアプリ",L"アプリ一覧",2);
        group(L"設定ファイル");
        change(L"現在の設定を保存",L"エクスポート",3);
        change(L"保存済みの設定を読み込む",L"インポート",4);
        change(L"機能と外観",L"初期化する",5);
        break;
    case 1:{
        group(L"マテリアル");
        add(102,SettingsColumns::equal,false,{selected(L"ガラス",6,cfg.glass),selected(L"ソフト半透明",7,!cfg.glass)});
        group(L"カラーモード");
        add(48,SettingsColumns::equal,true,{selected(L"ライト",8,!cfg.systemTheme&&cfg.light),
            selected(L"ダーク",9,!cfg.systemTheme&&!cfg.light),selected(L"システム",57,cfg.systemTheme)});
        group(L"アクセントカラー");
        const wchar_t* colors[]{L"ミント",L"青磁",L"アンバー",L"アイリス"};
        change(L"アクセント",colors[cfg.tint],51);
        group(L"壁紙連動");
        toggle(L"壁紙からアクセントを取得",58,cfg.wallAccent);
        group(L"サイズと形状");
        change(L"インターフェイス倍率", (std::to_wstring(cfg.uiScale)+L"%").c_str(),47);
        sliderRow(L"角丸",60,16,32,cfg.corner,L" DIP");
        sliderRow(L"モジュールの余白",61,6,16,cfg.spacing,L" DIP");
        sliderRow(L"素材の不透明度",62,75,100,cfg.surfaceOpacity,L"%");
        group(L"アニメーション");
        toggle(L"動きを抑制",10,cfg.reduceMotion);
        group(L"フォント");
        change(L"表示フォント",cfg.face.c_str(),52);
        break;
    }
    case 2:
        group(L"配置");
        toggle(L"画面上端の作業領域を確保",11,cfg.reserveTop);
        group(L"時計");
        toggle(L"Windows の追加時計を表示",63,cfg.showAdditionalClocks);
        group(L"モジュール順");
        toolList=child(body,L"LISTBOX",L"モジュール順",setting+92,0,0,1,1,
            WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);
        for(auto id:cfg.modules)SendMessageW(toolList,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(modules[id-1]));
        add(168,SettingsColumns::single,true,{toolList});
        add(48,SettingsColumns::equal,true,{action(L"上へ",12),action(L"下へ",13),action(L"非表示",14),action(L"追加",15)});
        break;
    case 3:
        group(L"表示方法");
        add(50,SettingsColumns::equal,true,{selected(L"重なりで自動非表示",16,!cfg.dockAlways),selected(L"常時表示",17,cfg.dockAlways)});
        note(L"アイコンの右クリックメニューからピン留めを変更できます。");
        break;
    case 4:
        group(L"壁紙ライブラリ");
        add(48,SettingsColumns::equal,true,{action(L"壁紙を追加",18),action(L"動画を終了",19)});
        galleryGrid();
        if(galleryButtons.empty())note(L"壁紙を追加すると、ここにサムネイルが表示されます。",68);
        else settingsRows.push_back({galleryButtons,112,SettingsColumns::gallery,true});
        add(49,SettingsColumns::equal,true,{action(L"前のページ",53),action(L"次のページ",54),action(L"お気に入り",55),action(L"適用",56)});
        group(L"動画再生");
        toggle(L"動画の省電力モード",20,cfg.saver);
        note(L"既定では通常作業中と最大化中も再生し、全画面ゲームで停止します。",50);
        change(L"ゲームの判定",L"ルールを保存",21);
        note(L"全画面で停止する実行ファイル名",32);
        gameEdit=edit(cfg.game,94);
        add(43,SettingsColumns::single,true,{gameEdit});
        note(L"全画面でも再生を続ける実行ファイル名",32);
        ruleEdit=edit(cfg.keepPlaying,95);
        add(43,SettingsColumns::single,true,{ruleEdit});
        break;
    case 5:
        group(L"表示する情報");
        toggle(L"日付・時計",32,cfg.clockWidget);
        toggle(L"システム情報",33,cfg.statsWidget);
        toggle(L"天気",34,cfg.weatherWidget);
        group(L"マテリアルと位置");
        toggle(L"背景透過型",35,cfg.widgetTransparent);
        add(46,SettingsColumns::equal,true,{selected(L"左下",36,cfg.widgetCorner==0),selected(L"右下",37,cfg.widgetCorner==1),
            selected(L"左上",38,cfg.widgetCorner==2),selected(L"右上",39,cfg.widgetCorner==3)});
        add(48,SettingsColumns::equal,true,{label(L"不透明度 "+std::to_wstring(cfg.widgetOpacity)+L"%"),action(L"下げる",40),action(L"上げる",41)});
        break;
    case 6:
        group(L"トップバー");
        toggle(L"メディア情報を表示",22,cfg.showMedia);
        note(L"Windows のシステムメディア制御に対応するアプリの再生情報を表示します。",52);
        break;
    case 7:
        group(L"通知センター");
        toggle(L"Windows の通知と連携",23,cfg.notificationAccess);
        toggle(L"トップバーに通知を表示",31,cfg.showNotifications);
        change(L"標準の通知・バナー",L"Windows 設定",24);
        group(L"履歴");
        toggle(L"永続履歴を保存",46,cfg.persistNotices);
        note(L"保存した通知履歴は、この Windows ユーザーで復号できる形式で暗号化します。",52);
        break;
    case 8:
        group(L"予報地点");
        note(L"市区町村を入力すると、Open-Meteo で検索します。",41);
        cityEdit=edit(cfg.city,96);
        add(49,SettingsColumns::action,true,{cityEdit,action(L"保存して更新",42)});
        note(forecast.current.empty()?(forecast.busy?L"取得中":L"現在の天気は未取得"):forecast.place+L"  "+forecast.current);
        if(!forecast.updated.empty())note((forecast.stale?L"前回の取得  ":L"観測時刻  ")+forecast.updated);
        group(L"表示と出典");
        toggle(L"トップバーに表示",43,cfg.weatherBar);
        toggle(L"ウィジェットに表示",34,cfg.weatherWidget);
        add(48,SettingsColumns::equal,true,{action(L"Open-Meteo",44),action(L"データライセンス",45)});
        break;
    case 9:
        group(L"システム情報");
        toggle(L"CPU と RAM をトップバーに表示",25,cfg.showMetrics);
        note(L"CPU とメモリの使用率は Windows から取得します。");
        break;
    case 10:
        group(L"キーボード操作");
        note(L"アプリ検索　　Ctrl + Alt + Space");
        note(L"タスクバー復旧　　Ctrl + Alt + Shift + F12");
        break;
    case 11:
        group(L"動画壁紙");
        toggle(L"動画の省電力モード",20,cfg.saver);
        note(L"停止中はフレーム転送を止めます。省電力モードでは最大化中も停止します。",56);
        break;
    case 12:
        group(L"標準タスクバー");
        add(49,SettingsColumns::equal,true,{action(L"一時表示",26),action(L"隠す",27)});
        toggle(L"起動時に標準タスクバーを隠す",28,cfg.hideTaskbar);
        note(L"緊急復旧　　Ctrl + Alt + Shift + F12");
        group(L"診断");
        change(L"ログと設定の保存先",L"フォルダーを開く",29);
        change(L"DesktopExtension",L"終了",30);
        break;
    case 13:
        group(L"バージョン");
        note(L"DesktopExtension v0.1.0-alpha.4");
        note(L"Windows 11 x64");
        break;
    }
    layoutSettings();
}

void App::layoutSettings() {
    if(!tool||!settingsBody.window||!settingsNav.window||settingsLayout)return;
    settingsLayout=true;
    RECT toolArea{};GetClientRect(tool,&toolArea);
    const int sidebar=p(settingsSidebar), header=p(settingsHeader);
    auto move=[](HWND control,int x,int y,int w,int h) {
        if(control)SetWindowPos(control,nullptr,x,y,std::max(1,w),std::max(1,h),
            SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOCOPYBITS|SWP_NOREDRAW);
    };
    move(GetDlgItem(tool,setting+98),toolArea.right-p(45),p(11),p(32),p(32));
    // Keep the native EDIT one line tall and draw its padded frame in the parent.
    TEXTMETRICW fontMetrics{};
    if(const auto dc=GetDC(tool)){
        const auto previous=SelectObject(dc,font);
        GetTextMetricsW(dc,&fontMetrics);
        SelectObject(dc,previous);ReleaseDC(tool,dc);
    }
    const int lineHeight=fontMetrics.tmHeight?fontMetrics.tmHeight:p(20);
    const auto moveEdit=[&](HWND control,int x,int top,int w,int leftPadding) {
        move(control,x+leftPadding,top+(p(settingsFieldHeight)-lineHeight)/2,
            w-leftPadding-p(settingsFieldPadding),lineHeight);
    };
    moveEdit(find,p(12),p(50),sidebar-p(11)-p(12),p(settingsSearchPadding));
    // Leave the window's native resize grips outside both clipped viewports.
    const int grip=p(7);
    move(settingsNav.window,grip,header,sidebar-grip,toolArea.bottom-header-p(15));
    move(settingsBody.window,sidebar+1,header,toolArea.right-sidebar-grip-1,toolArea.bottom-header-p(13));
    RECT navArea{},mainArea{};
    GetClientRect(settingsNav.window,&navArea);GetClientRect(settingsBody.window,&mainArea);
    auto& navigation=settingsNav;
    auto& main=settingsBody;
    navigation.extent=p(12)+static_cast<int>(settingsLinks.size())*p(35);
    navigation.scroll=std::clamp(navigation.scroll,0,std::max(0,navigation.extent-height(navArea)));
    for(size_t i=0;i<settingsLinks.size();++i)
        move(settingsLinks[i],p(9)-grip,p(4)+static_cast<int>(i)*p(35)-navigation.scroll,sidebar-p(23),p(33));

    const int outer=p(22), gutter=p(8);
    const int left=outer, content=std::max(p(200),width(mainArea)-outer*2-p(settingsScrollRail));
    const auto columns=[&](const SettingsRow& row) {
        if(row.columns==SettingsColumns::gallery)return content>=p(420)?3:2;
        if(row.columns==SettingsColumns::equal)
            return std::max(1,std::min(static_cast<int>(row.controls.size()),(content+gutter)/p(row.grouped?102:150)));
        return static_cast<int>(row.controls.size());
    };
    const auto lines=[&](const SettingsRow& row) {
        const int count=static_cast<int>(row.controls.size()), cols=columns(row);
        return count&&cols?(count+cols-1)/cols:1;
    };
    main.extent=p(26);
    for(const auto& row:settingsRows)main.extent+=p(row.height)*lines(row);
    main.scroll=std::clamp(main.scroll,0,std::max(0,main.extent-height(mainArea)));
    main.sections.clear();main.rules.clear();
    int y=p(4)-main.scroll;
    bool inSection=false;
    for(const auto& row:settingsRows) {
        const int cols=std::max(1,columns(row)), rowHeight=p(row.height), totalHeight=lines(row)*rowHeight;
        if(row.grouped) {
            if(!inSection)main.sections.push_back({left,y,left+content,y+totalHeight});
            else{
                main.sections.back().bottom=y+totalHeight;
                main.rules.push_back({left+p(13),y,left+content-p(13),y+1});
            }
        }
        inSection=row.grouped;
        for(size_t i=0;i<row.controls.size();++i) {
            const auto cell=static_cast<int>(i), col=cell%cols, line=cell/cols;
            const bool materialCards=!row.grouped&&row.columns==SettingsColumns::equal;
            const int padding=materialCards?0:row.columns==SettingsColumns::gallery?p(5):p(9);
            int x=left+padding, w=content-padding*2;
            int top=y+line*rowHeight+p(4), h=rowHeight-p(8);
            if(row.columns==SettingsColumns::equal||row.columns==SettingsColumns::gallery){
                const int step=(w+gutter)/cols;
                x+=step*col;w=step-gutter;
            }else if(row.columns==SettingsColumns::action){
                const int right=std::clamp(w*43/100,p(102),p(210));
                if(col==0)w-=right+gutter;
                else{x+=w-right;w=right;}
            }else if(row.columns==SettingsColumns::slider){
                const int labelWidth=w*38/100, value=p(57);
                if(col==0)w=labelWidth;
                else if(col==1){x+=labelWidth;w-=labelWidth+value;}
                else{x+=w-value;w=value;}
            }
            const auto control=row.controls[i];
            if(control==gameEdit||control==ruleEdit||control==cityEdit)
                moveEdit(control,x,top+(h-p(settingsFieldHeight))/2,w,p(settingsFieldPadding));
            else move(control,x,top,w,h);
        }
        y+=totalHeight;
    }
    settingsLayout=false;
    RedrawWindow(tool,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN|RDW_NOERASE|RDW_UPDATENOW);
}

RECT App::settingsEditFrame(HWND edit) const {
    RECT frame{};
    GetWindowRect(edit,&frame);
    MapWindowPoints(HWND_DESKTOP,GetParent(edit),reinterpret_cast<POINT*>(&frame),2);
    frame.left-=p(edit==find?settingsSearchPadding:settingsFieldPadding);
    frame.right+=p(settingsFieldPadding);
    frame.top-=(p(settingsFieldHeight)-height(frame))/2;
    frame.bottom=frame.top+p(settingsFieldHeight);
    return frame;
}

void App::drawSettingsEdit(HDC dc,HWND edit,const ui::Theme& c) const {
    if(!edit)return;
    const auto frame=settingsEditFrame(edit);
    ui::card(dc,frame,p(8),c.base,GetFocus()==edit?c.focus:c.line);
    if(edit==find)
        ui::icon(dc,Glyph::search,symbolAt(frame.left+p(8),frame.top+(height(frame)-p(15))/2,p(15)),c.quiet);
}

bool App::focusSettingsEditAt(HWND parent,POINT point) const {
    for(auto edit:{find,gameEdit,ruleEdit,cityEdit}){
        if(!edit||GetParent(edit)!=parent)continue;
        const auto frame=settingsEditFrame(edit);
        if(PtInRect(&frame,point)){SetFocus(edit);return true;}
    }
    return false;
}

RECT App::settingsScrollTrack(const SettingsPane& pane) const {
    RECT area{};GetClientRect(pane.window,&area);
    if(pane.extent<=height(area)||height(area)<p(55))return {};
    return {area.right-p(settingsScrollRail),p(7),area.right,area.bottom-p(7)};
}

RECT App::settingsThumb(const SettingsPane& pane,RECT track) const {
    const int viewport=height(track)+2*p(7);
    const int h=std::max(p(24),MulDiv(height(track),viewport,pane.extent));
    const int y=track.top+MulDiv(pane.scroll,height(track)-h,pane.extent-viewport);
    return {track.left,y,track.right,y+h};
}

void App::scrollSettings(SettingsPane& pane,int scroll) {
    RECT area{};GetClientRect(pane.window,&area);
    scroll=std::clamp(scroll,0,std::max(0,pane.extent-height(area)));
    if(scroll==pane.scroll)return;
    pane.scroll=scroll;
    layoutSettings();
}

void App::ensureSettingVisible(HWND control) {
    if(settingsLayout||!control)return;
    const auto parent=GetParent(control);
    auto* pane=parent==settingsNav.window?&settingsNav:parent==settingsBody.window?&settingsBody:nullptr;
    if(!pane||!pane->window)return;
    RECT bounds{}, client{};
    GetWindowRect(control,&bounds);GetClientRect(parent,&client);
    MapWindowPoints(HWND_DESKTOP,parent,reinterpret_cast<POINT*>(&bounds),2);
    if(bounds.top<p(3))scrollSettings(*pane,pane->scroll+bounds.top-p(3));
    else if(bounds.bottom>client.bottom-p(3))scrollSettings(*pane,pane->scroll+bounds.bottom-client.bottom+p(3));
}

LRESULT App::settingsPaneMessage(SettingsPane& pane,UINT message,WPARAM w,LPARAM l) {
    const auto window=pane.window;
    const auto c=palette();
    if(message==WM_ERASEBKGND)return 1;
    if(message==WM_PAINT) {
        PAINTSTRUCT ps{};auto screenDc=BeginPaint(window,&ps);
        RECT client{};GetClientRect(window,&client);
        ui::buffered(screenDc,client,[&](HDC dc,const RECT& area){
            const auto background=window==settingsNav.window?c.sidebar:c.base;
            ui::fill(dc,area,background);
            for(auto section:pane.sections)ui::card(dc,section,p(11),c.card);
            for(auto line:pane.rules)ui::fill(dc,line,c.line);
            if(window==settingsBody.window)
                for(auto edit:{gameEdit,ruleEdit,cityEdit})drawSettingsEdit(dc,edit,c);
            auto track=settingsScrollTrack(pane);
            if(!IsRectEmpty(&track)){
                InflateRect(&track,-p(4),0);
                const auto thumb=settingsThumb(pane,track);
                const bool dragging=pane.dragOffset>=0;
                ui::card(dc,track,width(track)/2,ui::mix(background,c.line,.75));
                ui::card(dc,thumb,width(thumb)/2,dragging?c.accent:
                    ui::mix(background,c.quiet,pane.scrollHover?.82:.62));
            }
        });
        EndPaint(window,&ps);
        return 0;
    }
    if(message==WM_COMMAND||message==WM_NOTIFY||message==WM_HSCROLL||message==WM_DRAWITEM||message==WM_MEASUREITEM) {
        if(message==WM_COMMAND&&(HIWORD(w)==BN_SETFOCUS||HIWORD(w)==EN_SETFOCUS))
            ensureSettingVisible(reinterpret_cast<HWND>(l));
        return SendMessageW(tool,message,w,l);
    }
    if(message==WM_CTLCOLOREDIT)return SendMessageW(tool,message,w,l);
    if(message==WM_CTLCOLORSTATIC||message==WM_CTLCOLORLISTBOX||
        message==WM_CTLCOLORBTN) {
        SetTextColor(reinterpret_cast<HDC>(w),c.text);SetBkColor(reinterpret_cast<HDC>(w),c.card);
        return reinterpret_cast<LRESULT>(cardBrush);
    }
    if(message==WM_MOUSEWHEEL) {
        scrollSettings(pane,pane.scroll-MulDiv(GET_WHEEL_DELTA_WPARAM(w),p(78),WHEEL_DELTA));
        return 0;
    }
    const POINT cursor{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
    if(message==WM_LBUTTONDOWN){
        const auto track=settingsScrollTrack(pane);
        if(PtInRect(&track,cursor)){
            const auto thumb=settingsThumb(pane,track);
            pane.dragOffset=PtInRect(&thumb,cursor)?cursor.y-thumb.top:height(thumb)/2;
            SetCapture(window);
            InvalidateRect(window,&track,FALSE);
            return settingsPaneMessage(pane,WM_MOUSEMOVE,MK_LBUTTON,l);
        }
        if(focusSettingsEditAt(window,cursor))return 0;
    }
    if(message==WM_MOUSEMOVE||message==WM_MOUSELEAVE||message==WM_CAPTURECHANGED){
        const auto track=settingsScrollTrack(pane);
        const bool hover=message==WM_MOUSEMOVE&&PtInRect(&track,cursor);
        if(hover!=pane.scrollHover||message==WM_CAPTURECHANGED){
            pane.scrollHover=hover;
            InvalidateRect(window,&track,FALSE);
            if(hover){
                TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,window,0};
                TrackMouseEvent(&tracking);
            }
        }
        if(message==WM_CAPTURECHANGED)pane.dragOffset=-1;
        if(message==WM_MOUSEMOVE&&pane.dragOffset>=0&&!IsRectEmpty(&track)){
            const auto thumb=settingsThumb(pane,track);
            const int travel=height(track)-height(thumb);
            const int range=pane.extent-height(track)-2*p(7);
            scrollSettings(pane,MulDiv(cursor.y-pane.dragOffset-track.top,range,std::max(1,travel)));
            return 0;
        }
    }
    if(message==WM_LBUTTONUP&&GetCapture()==window){ReleaseCapture();return 0;}
    return DefWindowProcW(window,message,w,l);
}

LRESULT CALLBACK App::settingLabelSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_PAINT){
        auto& app=*reinterpret_cast<App*>(context);
        auto& pane=app.settingsBody;
        const auto& c=app.palette();
        PAINTSTRUCT ps{};auto screenDc=BeginPaint(hwnd,&ps);
        RECT client{};GetClientRect(hwnd,&client);
        POINT origin{};MapWindowPoints(hwnd,pane.window,&origin,1);
        const bool grouped=std::any_of(pane.sections.begin(),pane.sections.end(),[&](const RECT& group){return PtInRect(&group,origin)!=FALSE;});
        ui::buffered(screenDc,client,[&](HDC dc,RECT area){
            ui::fill(dc,area,grouped?c.card:c.base);
            area.left+=app.p(5);area.right-=app.p(3);
            const auto text=windowText(hwnd);
            const HFONT font=key?app.smallFont:app.font;
            auto previous=SelectObject(dc,font);
            RECT measured=area;
            DrawTextW(dc,text.c_str(),-1,&measured,DT_CALCRECT|DT_WORDBREAK|DT_NOPREFIX);
            SelectObject(dc,previous);
            if(height(measured)<=app.p(25))surfaceText(dc,text,area,font,key?c.quiet:c.text);
            else {
                area.top+=std::max(0,(height(area)-height(measured))/2);
                ui::label(dc,text,area,font,key?c.quiet:c.text,DT_WORDBREAK|DT_END_ELLIPSIS);
            }
        });
        EndPaint(hwnd,&ps);
        return 0;
    }
    if(msg==WM_SETTEXT&&IsWindowVisible(hwnd)){
        // A static control draws new text itself, outside WM_PAINT; suppress that and repaint once.
        SendMessageW(hwnd,WM_SETREDRAW,FALSE,0);
        const auto result=DefSubclassProc(hwnd,msg,w,l);
        SendMessageW(hwnd,WM_SETREDRAW,TRUE,0);
        InvalidateRect(hwnd,nullptr,FALSE);
        return result;
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,settingLabelSkin,key);
    return DefSubclassProc(hwnd,msg,w,l);
}

LRESULT CALLBACK App::settingsSearchSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    if((msg==WM_PAINT||msg==WM_PRINTCLIENT)&&GetFocus()!=hwnd&&GetWindowTextLengthW(hwnd)==0){
        const auto& app=*reinterpret_cast<App*>(context);
        const auto c=app.palette();
        PAINTSTRUCT ps{};
        const auto dc=msg==WM_PAINT?BeginPaint(hwnd,&ps):reinterpret_cast<HDC>(w);
        RECT area{};
        GetClientRect(hwnd,&area);
        ui::buffered(dc,area,[&](HDC buffer,RECT bounds){
            ui::fill(buffer,bounds,c.base);
            surfaceText(buffer,settingsSearchCue,bounds,app.font,c.quiet);
        });
        if(msg==WM_PAINT)EndPaint(hwnd,&ps);
        return 0;
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,settingsSearchSkin,key);
    return DefSubclassProc(hwnd,msg,w,l);
}
