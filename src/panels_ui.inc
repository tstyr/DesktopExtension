void App::panelWidgets() {
    for(auto ctrl:panelChildren)DestroyWindow(ctrl);
    panelChildren.clear();list=nullptr;slider=nullptr;
    const int inset=panel==Panel::fresh||panel==Panel::calendar?0:26;
    const auto add=[&](const wchar_t* title,int id,int x,int y,int w,int h=34) {
        auto handle=button(dropdown,title,detail+id,x,y-inset,w,h);panelChildren.push_back(handle);return handle;
    };
    const auto selection=[&](int id,int x,int y,int w,int h,const wchar_t* title) {
        list=child(dropdown,L"LISTBOX",title,detail+id,x,y-inset,w,h,WS_TABSTOP|WS_VSCROLL|LBS_NOTIFY|LBS_NOINTEGRALHEIGHT|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS);
        SetWindowSubclass(list,scrollSkin,0,0);
        panelChildren.push_back(list);
        SendMessageW(list,LB_SETITEMHEIGHT,0,p(listItemHeight(detail+id)));
    };
    const auto range=[&](int id,const wchar_t* title,int x,int y,int w,int maximum,int value) {
        auto handle=child(dropdown,TRACKBAR_CLASSW,title,detail+id,x,y-inset,w,31,WS_TABSTOP|TBS_NOTICKS);
        SetWindowSubclass(handle,sliderSkin,0,reinterpret_cast<DWORD_PTR>(this));
        SendMessageW(handle,TBM_SETRANGE,FALSE,MAKELPARAM(0,maximum));SendMessageW(handle,TBM_SETPOS,TRUE,value);
        panelChildren.push_back(handle);
        if(id!=33)slider=handle;
        return handle;
    };
    const auto row=[&](const std::wstring& value){SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(value.c_str()));};
    switch(panel){
    case Panel::media:{
        add(L"前の曲",1,126,135,38,38);
        add(L"再生",2,179,130,48,48);
        add(L"次の曲",3,242,135,38,38);
        auto position=range(30,L"再生位置",59,180,283,mediaSliderMax,0);
        SendMessageW(position,TBM_SETLINESIZE,0,mediaSliderMax/100);
        SendMessageW(position,TBM_SETPAGESIZE,0,mediaSliderMax/10);
        add(L"セッション",22,293,138,95,32);
        mediaSecond=-1;
        updateMediaControls();
        updateMediaProgress();
        break;
    }
    case Panel::notice:{
        visibleNotices.clear(); noticeIds.clear();
        if(!snapshot.notificationEnabled||snapshot.access!=1){
            add(snapshot.notificationEnabled?L"再接続":L"通知連携を有効にする",4,22,166,221);
            add(L"Windows の通知設定",5,22,214,177);
            add(L"通知アクセスの設定",18,208,214,177);
            break;
        }
        visibleNotices=history?std::vector<Notice>(snapshot.recent.begin(),snapshot.recent.end()):snapshot.notices;
        std::stable_sort(visibleNotices.begin(),visibleNotices.end(),[](const auto& a,const auto& b){return a.app<b.app;});
        selection(40,18,105,423,214,L"通知の一覧");
        for(const auto& notice:visibleNotices){row(notice.app+L" "+notice.title);noticeIds.push_back(notice.id);}
        if(!noticeIds.empty())SendMessageW(list,LB_SETCURSEL,0,0);
        add(history?L"現在の通知":L"履歴",6,21,329,102);
        EnableWindow(add(history?L"履歴から除く":L"通知を閉じる",7,132,329,138),!visibleNotices.empty());
        EnableWindow(add(history?L"履歴を消去":L"表示分を閉じる",24,278,329,147),!visibleNotices.empty());
        break;
    }
    case Panel::control:{
        auto home=controlPage==ControlPage::overview;
        if(!home)add(L"戻る",25,21,51,37,32);
        if(home){
            float volume{};bool mute{};
            const bool audioAvailable=SUCCEEDED(defaultVolume(volume,mute));
            add(L"Wi-Fi",10,18,82,192,61);add(L"Bluetooth",11,220,82,192,61);
            auto level=range(31,L"システム音量",24,184,322,100,static_cast<int>(volume*100));
            EnableWindow(level,audioAvailable);
            EnableWindow(add(mute?L"消音解除":L"ミュート",8,361,165,41,42),audioAvailable);
            if(radio.brightness>=0)range(33,L"ディスプレイの明るさ",126,233,270,100,radio.brightness);
            else add(L"明るさ",12,24,231,382,38);
            add(L"オーディオ出力",9,24,282,382,36);add(L"アプリ別音量",17,24,320,382,36);
            add(L"設定",13,375,45,34,31);
        }else if(controlPage==ControlPage::output){
            selection(42,20,100,387,171,L"出力デバイス");
            auto names=outputDevices();size_t first=0;
            while(first<names.size()){
                auto end=names.find(L"\r\n",first);
                row(names.substr(first,end-first));
                if(end==std::wstring::npos)break;
                first=end+2;
            }
            add(L"Windows サウンド設定を開く",19,21,293,232);
        }else if(controlPage==ControlPage::mixer){
            selection(43,20,99,387,145,L"アプリ別オーディオ セッション");
            for(const auto& stream:audio)row(stream.name);
            if(!audio.empty()){
                SendMessageW(list,LB_SETCURSEL,0,0);
                range(32,L"選択したアプリの音量",20,249,288,100,static_cast<int>(audio.front().volume*100));
                add(L"消音",26,316,249,88,31);
            }
            add(L"Windows 音量ミキサー",27,21,298,192);
        }else add(controlPage==ControlPage::network?L"Windows Wi-Fi 設定を開く":L"Windows Bluetooth 設定を開く",19,21,221,243);
        break;
    }
    case Panel::weather:
        add(L"Open-Meteo",21,18,346,125);add(L"天気の設定",20,150,346,127);break;
    case Panel::calendar:
        add(L"前の月",calendarPrevious,225,14,34,30);
        add(L"次の月",calendarNext,263,14,34,30);
        add(L"今日",calendarToday,217,253,80,30);
        break;
    case Panel::wallpaper:
        add(L"追加",14,20,110,113);add(L"ギャラリー",15,143,110,136);add(L"動画停止",16,289,110,142);
        selection(41,18,154,437,140,L"最近使った壁紙");
        for(const auto& path:cfg.gallery)row(filename(path));
        break;
    default:break;
    }
}
void App::updateMediaControls() {
    const auto& media=snapshot.media;
    const auto enable=[&](int id,bool enabled){
        if(const auto control=GetDlgItem(dropdown,detail+id);control&&(IsWindowEnabled(control)!=FALSE)!=enabled)
            EnableWindow(control,enabled);
    };
    enable(1,media.previous);
    enable(2,media.toggle);
    enable(3,media.next);
    const auto play=GetDlgItem(dropdown,detail+2);
    const auto caption=media.playing?L"一時停止":L"再生";
    if(play&&windowText(play)!=caption)SetWindowTextW(play,caption);
    if(const auto sessions=GetDlgItem(dropdown,detail+22);sessions){
        const bool visible=(GetWindowLongPtrW(sessions,GWL_STYLE)&WS_VISIBLE)!=0;
        const bool available=snapshot.mediaSources.size()>1;
        if(visible!=available)ShowWindow(sessions,available?SW_SHOWNA:SW_HIDE);
    }
}
long long App::mediaPosition() const {
    const auto& media=snapshot.media;
    if(media.canSeek()&&slider&&GetCapture()==slider)
        return mediaSeekTarget(static_cast<int>(SendMessageW(slider,TBM_GETPOS,0,0)));
    if(media.canSeek()&&media.pendingPosition)return std::clamp(*media.pendingPosition,media.minSeek,media.maxSeek);
    return media.positionNow(ticks());
}
long long App::mediaSeekTarget(int sliderValue) const {
    const auto& media=snapshot.media;
    const auto target=media.length/mediaSliderMax*sliderValue+(media.length%mediaSliderMax)*sliderValue/mediaSliderMax;
    return std::clamp(target,media.minSeek,media.maxSeek);
}
void App::commitMediaSeek() {
    const auto& media=snapshot.media;
    if(panel==Panel::media&&requestedPanel==Panel::media&&slider&&services&&media.canSeek())
        services->seekMedia(media.item,mediaSeekTarget(static_cast<int>(SendMessageW(slider,TBM_GETPOS,0,0))));
}
void App::updateMediaProgress(bool timelineChanged) {
    const auto& media=snapshot.media;
    const auto position=mediaPosition();
    if(slider){
        const bool seekable=media.canSeek();
        if((IsWindowEnabled(slider)!=FALSE)!=seekable)EnableWindow(slider,seekable);
        if(GetCapture()!=slider){
            const auto value=mediaSliderValue(position,media.length);
            if(SendMessageW(slider,TBM_GETPOS,0,0)!=value)SendMessageW(slider,TBM_SETPOS,TRUE,value);
        }
    }
    const auto seconds=media.length>0?position/10000000:-1;
    if(timelineChanged||seconds!=mediaSecond){
        mediaSecond=seconds;
        const auto timeline=dropdownContent({p(18),p(180),p(395),p(211)});
        InvalidateRect(dropdown,&timeline,FALSE);
    }
}
void App::panelCommand(int id,int event) {
    if(panel==Panel::calendar){
        if(id==calendarPrevious)changeCalendarMonth(-1);
        if(id==calendarNext)changeCalendarMonth(1);
        if(id==calendarToday)changeCalendarMonth(0);
        return;
    }
    if(id>=1&&id<=3&&services)services->transport(id==1?2:id==2?1:3);
    if(id==4&&services){cfg.notificationAccess=true;services->requestNotifications();dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);}
    if(id==5)launchTarget(L"ms-settings:notifications");
    if(id==18)launchTarget(L"ms-settings:privacy-notifications");
    if(id==6){history=!history;panelWidgets();layoutDropdown();}
    if((id==7||id==24)&&services&&list){
        const auto at=SendMessageW(list,LB_GETCURSEL,0,0);
        for(size_t i=0;i<visibleNotices.size();++i){
            if(id!=24&&static_cast<LRESULT>(i)!=at)continue;
            if(history)services->removeFromHistory(visibleNotices[i].id,visibleNotices[i].time);
            else services->removeNotification(visibleNotices[i].id);
        }
    }
    if(id==8){
        float volume{};bool mute{};
        if(SUCCEEDED(defaultVolume(volume,mute))){
            const bool requested=!mute;
            defaultVolume(volume,mute,nullptr,&requested);
        }
        panelWidgets();layoutDropdown();
    }
    if(id==9||id==10||id==11||id==17||id==25){
        audio.clear();
        controlPage=id==9?ControlPage::output:id==10?ControlPage::network:id==11?ControlPage::radio:id==17?
            ControlPage::mixer:ControlPage::overview;
        if(controlPage==ControlPage::mixer)audio=audioStreams();
        panelWidgets();layoutDropdown();
    }
    if(id==12)launchTarget(L"ms-settings:display");
    if(id==13)showTool(Tool::settings);
    if(id==14)applyWallpaper(selectFile(dropdown,L"壁紙\0*.jpg;*.jpeg;*.png;*.bmp;*.mp4;*.webm;*.mkv;*.mov;*.wmv;*.m4v;*.avi\0すべて\0*.*\0"));
    if(id==15){page=4;showTool(Tool::settings);}
    if(id==16){cfg.video.clear();startVideo({});dirtyConfig=true;SetTimer(bar,saveTimer,350,nullptr);}
    if(id==19)launchTarget(controlPage==ControlPage::network?L"ms-settings:network-wifi":controlPage==ControlPage::radio?
        L"ms-settings:bluetooth":L"ms-settings:sound");
    if(id==20){page=8;showTool(Tool::settings);}
    if(id==21)launchTarget(L"https://open-meteo.com/");
    if(id==22&&services){
        const auto menu=CreatePopupMenu();
        AppendMenuW(menu,MF_STRING,1,L"Windows の現在のセッション");
        const auto sources=snapshot.mediaSources;
        for(size_t i=0;i<sources.size();++i)AppendMenuW(menu,MF_STRING,i+2,sources[i].c_str());
        POINT cursor{};GetCursorPos(&cursor);
        const auto item=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,cursor.x,cursor.y,0,dropdown,nullptr);
        DestroyMenu(menu);
        if(item==1)services->selectMedia({});
        else if(item>=2&&static_cast<size_t>(item-2)<sources.size())services->selectMedia(sources[item-2]);
    }
    if(id==41&&event==LBN_DBLCLK&&list){
        auto at=SendMessageW(list,LB_GETCURSEL,0,0);
        if(at>=0&&static_cast<size_t>(at)<cfg.gallery.size())applyWallpaper(std::wstring(cfg.gallery[at]));
    }
    if((id==26||id==43)&&list){
        const auto at=SendMessageW(list,LB_GETCURSEL,0,0);
        if(at>=0&&static_cast<size_t>(at)<audio.size()){
            auto& stream=audio[at];
            if(id==26){
                if(SUCCEEDED(stream.control->SetMute(!stream.muted,nullptr)))stream.muted=!stream.muted;
            }
            if(slider)SendMessageW(slider,TBM_SETPOS,TRUE,static_cast<LPARAM>(stream.volume*100));
            SetDlgItemTextW(dropdown,detail+26,stream.muted?L"消音解除":L"消音");
        }
    }
    if(id==27)launchTarget(L"ms-settings:apps-volume");
}
void App::drawBar(HDC dc,RECT area) {
    const auto& c=palette();
    ui::fill(dc,area,barGlass?paintKey:c.base);
    if(!barGlass)ui::card(dc,area,currentBarRadius(),CLR_INVALID,c.line);
}
void App::drawDropdown(HDC dc,RECT area) {
    const auto& c=palette();
    ui::fill(dc,area,dropdownGlass?paintKey:c.base);
    if(!dropdownGlass)ui::card(dc,area,p(cfg.corner),CLR_INVALID,c.line);
    if(panel==Panel::closed)return;
    if(panel==Panel::calendar){drawCalendar(dc,area);return;}

    if(panel==Panel::media)drawMediaDetails(dc,area);
    drawPanelContent(dc,area);
    if(panel==Panel::monitor){
        surfaceText(dc,L"システム監視",dropdownContent({p(22),p(54),area.right-p(20),p(81)}),heading,c.text);
        const std::array<std::pair<std::wstring,std::wstring>,3> values{{{L"CPU",pct(metrics.cpu)},
            {L"メモリ",pct(metrics.ram)},{L"GPU 3D",pct(telemetry.gpu)}}};
        for(int i=0;i<3;++i){
            const int x=p(21+i*125);
            ui::card(dc,dropdownContent({x,p(89),x+p(115),p(150)}),p(12),c.card,c.line);
            surfaceText(dc,values[i].first,dropdownContent({x+p(12),p(96),x+p(112),p(114)}),smallFont,c.quiet);
            surfaceText(dc,values[i].second,dropdownContent({x+p(12),p(115),x+p(112),p(141)}),heading,c.text);
        }
        RECT graph=dropdownContent({p(22),p(163),p(396),p(230)});
        ui::card(dc,graph,p(12),c.card,c.line);
        InflateRect(&graph,-p(9),-p(9));
        if(metrics.history.size()>1){
            auto pen=CreatePen(PS_SOLID,p(2),c.accent);auto old=SelectObject(dc,pen);
            int i=0;
            for(auto value:metrics.history){
                int x=graph.left+(width(graph)-1)*i/static_cast<int>(metrics.history.size()-1);
                int y=graph.bottom-(height(graph)-1)*value/100;
                if(i++==0)MoveToEx(dc,x,y,nullptr);else LineTo(dc,x,y);
            }
            SelectObject(dc,old);DeleteObject(pen);
        }
        auto net=telemetry.networkAvailable?L"受信 "+std::to_wstring(static_cast<int>(telemetry.received/1024))+L" / 送信 "+
            std::to_wstring(static_cast<int>(telemetry.sent/1024))+L" KiB/s":L"通信速度  —";
        surfaceText(dc,net,dropdownContent({p(22),p(238),area.right-p(20),p(263)}),smallFont,c.quiet);
    }
    if(panel==Panel::weather){
        ui::icon(dc,Glyph::cloud,dropdownContent(symbolAt(p(22),p(61),p(35))),c.accent);
        surfaceText(dc,forecast.place.empty()?L"天気":forecast.place,dropdownContent({p(72),p(55),area.right-p(22),p(85)}),heading,c.text);
        const auto value=forecast.current.empty()?(forecast.busy?L"取得中":L"天気を取得できません"):forecast.current;
        surfaceText(dc,value,dropdownContent({p(72),p(87),area.right-p(22),p(113)}),bold,c.accent);
        surfaceText(dc,forecast.updated.empty()?L"":(forecast.stale?L"前回の取得  ":L"更新  ")+forecast.updated,
            dropdownContent({p(22),p(113),area.right-p(22),p(142)}),smallFont,c.quiet);
        ui::card(dc,dropdownContent({p(18),p(149),p(259),p(328)}),p(13),c.card,c.line);
        ui::card(dc,dropdownContent({p(271),p(149),area.right-p(18),p(328)}),p(13),c.card,c.line);
        surfaceText(dc,L"週間予報",dropdownContent({p(32),p(161),p(244),p(186)}),bold,c.text);
        surfaceText(dc,L"時間別",dropdownContent({p(285),p(161),area.right-p(32),p(186)}),bold,c.text);
        ui::label(dc,forecast.daily,dropdownContent({p(31),p(192),p(249),p(319)}),smallFont,c.quiet,DT_WORDBREAK|DT_EDITCONTROL);
        ui::label(dc,forecast.hourly,dropdownContent({p(284),p(192),area.right-p(27),p(319)}),smallFont,c.quiet,DT_WORDBREAK|DT_EDITCONTROL);
    }
}
