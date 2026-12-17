namespace {
constexpr wchar_t buttonHover[] = L"DesktopExtension.ButtonHover";
template<class Paint>
void bufferedPaint(HDC target,const RECT& dirty,Paint paint) {
    if(IsRectEmpty(&dirty))return;
    HDC bufferDc{};
    const auto buffer=BeginBufferedPaint(target,&dirty,BPBF_COMPATIBLEBITMAP,nullptr,&bufferDc);
    if(!buffer){paint(target);return;}
    paint(bufferDc);
    EndBufferedPaint(buffer,TRUE);
}
constexpr int mediaSliderMax=1000;
constexpr int controlRowLeft=20,controlRowRight=410;
constexpr int controlVolumeTop=152,controlRowStep=51,controlRowHeight=44;
constexpr int controlSliderLeft=151,controlSliderWidth=211;
int mediaSliderValue(long long position,long long length) {
    return length>0?static_cast<int>(std::lround(mediaSliderMax*(static_cast<double>(position)/length))):0;
}
RECT sliderTrack(RECT area,int pad,int line) {
    const int middle=height(area)/2;
    return {pad,middle-line/2,area.right-pad,middle+line/2+1};
}
RECT symbolAt(int x,int y,int s) {return {x,y,x+s,y+s};}
Glyph networkGlyph(const RadioStatus& radio) {return radio.usesEthernet()?Glyph::ethernet:Glyph::wifi;}
void surfaceText(HDC dc,std::wstring_view text,RECT area,HFONT font,COLORREF color) {
    ui::label(dc,text,area,font,color,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS);
}
std::wstring mediaLength(long long position) {
    const auto seconds=std::max(0LL,position/10000000);
    return std::to_wstring(seconds/60)+L":"+(seconds%60<10?L"0":L"")+std::to_wstring(seconds%60);
}
}
bool App::tracksButtonHover(HWND target) const {
    const auto parent=GetParent(target);
    if(parent==bar)return false;
    if(parent==dropdown)return panel!=Panel::media&&panel!=Panel::control;
    return toolType!=Tool::settings||
        (parent!=tool&&parent!=settingsBody.window&&parent!=settingsNav.window);
}
LRESULT CALLBACK App::buttonSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    if(msg==WM_ERASEBKGND)return 1;
    if(GetParent(hwnd)==app.dock) {
        if(msg==WM_MOUSEMOVE){
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
            TrackMouseEvent(&tracking);
            app.updateDockHover();
        }
        if(msg==WM_MOUSELEAVE)app.updateDockHover();
        if(msg==WM_LBUTTONDOWN||msg==WM_RBUTTONDOWN)app.closePreview();
        if(msg==WM_LBUTTONDOWN){app.dragDock=GetDlgCtrlID(hwnd)-dockId;GetCursorPos(&app.dragOrigin);app.dragActive=false;}
        if(msg==WM_MOUSEMOVE&&app.dragDock>0&&(w&MK_LBUTTON)){
            POINT cursor{};GetCursorPos(&cursor);
            if(!app.dragActive&&(std::abs(cursor.x-app.dragOrigin.x)>app.p(8)||std::abs(cursor.y-app.dragOrigin.y)>app.p(8))){
                app.dragActive=true;app.dockMenuOpen=true;app.closePreview();
            }
        }
        if(msg==WM_LBUTTONUP){
            const int source=std::exchange(app.dragDock,-1);
            if(std::exchange(app.dragActive,false)){
                POINT local{};GetCursorPos(&local);ScreenToClient(app.dock,&local);
                auto hit=ChildWindowFromPointEx(app.dock,local,CWP_SKIPINVISIBLE);
                const int insertion=hit?GetDlgCtrlID(hit)-dockId:-1;
                app.dockMenuOpen=false;
                SendMessageW(hwnd,WM_CANCELMODE,0,0);
                if(insertion>0)app.reorderDock(source,insertion);
                return 0;
            }
        }
        if(msg==WM_CAPTURECHANGED&&app.dragActive){app.dragActive=false;app.dockMenuOpen=false;app.dragDock=-1;}
        if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,buttonSkin,key);
        return DefSubclassProc(hwnd,msg,w,l);
    }
    if(hwnd==app.barItems[4].button){
        if(msg==WM_MOUSEMOVE&&!app.clockHoverTracking&&app.cfg.showAdditionalClocks&&
            app.requestedPanel!=Panel::calendar&&app.panel!=Panel::calendar&&
            !IsWindowVisible(app.clockTip.window)){
            TRACKMOUSEEVENT event{sizeof(event),TME_HOVER|TME_LEAVE,hwnd,HOVER_DEFAULT};
            app.clockHoverTracking=TrackMouseEvent(&event)!=FALSE;
        }
        if(msg==WM_MOUSEHOVER){
            app.clockHoverTracking=false;
            app.showClockTip();
        }
        if(msg==WM_MOUSELEAVE||msg==WM_NCDESTROY){
            app.clockHoverTracking=false;
            app.hideTip(app.clockTip);
        }
        if(msg==WM_LBUTTONDOWN||msg==WM_RBUTTONDOWN)app.hideTip(app.clockTip);
    }
    if(msg==WM_MOUSEMOVE&&app.tracksButtonHover(hwnd)&&!GetPropW(hwnd,buttonHover)){
        SetPropW(hwnd,buttonHover,reinterpret_cast<HANDLE>(1));
        TRACKMOUSEEVENT event{sizeof(event),TME_LEAVE,hwnd,0};
        TrackMouseEvent(&event);InvalidateRect(hwnd,nullptr,FALSE);
    }
    if(msg==WM_MOUSELEAVE&&RemovePropW(hwnd,buttonHover)){
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    if(msg==WM_LBUTTONDOWN||msg==WM_RBUTTONDOWN){
        SendMessageW(GetAncestor(hwnd,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
    }
    if(msg==WM_NCDESTROY){
        if(app.dropdownHover==hwnd)app.dropdownHover=nullptr;
        RemovePropW(hwnd,buttonHover); RemoveWindowSubclass(hwnd,buttonSkin,key);
    }
    return DefSubclassProc(hwnd,msg,w,l);
}
LRESULT CALLBACK App::sliderSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR context) {
    auto& app=*reinterpret_cast<App*>(context);
    const bool mediaTrack=app.panel==Panel::media&&hwnd==app.slider;
    if(msg==WM_ERASEBKGND)return 1;
    if(msg==WM_PAINT){
        PAINTSTRUCT ps{};auto dc=BeginPaint(hwnd,&ps);RECT area{};GetClientRect(hwnd,&area);
        const auto& c=app.palette();
        const auto parent=GetParent(hwnd);
        const bool controlRow=parent==app.dropdown&&app.panel==Panel::control&&app.controlPage==ControlPage::overview;
        bufferedPaint(dc,ps.rcPaint,[&](HDC output){
            ui::fill(output,area,controlRow||parent==app.settingsBody.window?c.card:
                parent==app.dropdown&&app.dropdownGlass?app.paintKey:c.base);
            const auto min=SendMessageW(hwnd,TBM_GETRANGEMIN,0,0),max=SendMessageW(hwnd,TBM_GETRANGEMAX,0,0);
            const int value=static_cast<int>(100*(SendMessageW(hwnd,TBM_GETPOS,0,0)-min)/std::max<LRESULT>(1,max-min));
            const auto track=sliderTrack(area,app.p(10),app.p(mediaTrack?5:7));
            ui::progress(output,track,value,c,IsWindowEnabled(hwnd));
            if(GetFocus()==hwnd&&!(SendMessageW(hwnd,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS))
                ui::card(output,{2,2,area.right-2,area.bottom-2},app.p(8),CLR_INVALID,c.focus);
        });
        EndPaint(hwnd,&ps);return 0;
    }
    if(msg==WM_NCDESTROY){RemoveWindowSubclass(hwnd,sliderSkin,key);return DefSubclassProc(hwnd,msg,w,l);}
    if(msg==WM_LBUTTONDOWN||msg==WM_LBUTTONDBLCLK)
        SendMessageW(GetAncestor(hwnd,GA_ROOT),WM_CHANGEUISTATE,MAKEWPARAM(UIS_SET,UISF_HIDEFOCUS),0);
    if(mediaTrack){
        const auto moveThumb=[&]{
            RECT area{};
            GetClientRect(hwnd,&area);
            const auto track=sliderTrack(area,app.p(10),app.p(5));
            if(width(track)<=0)return;
            const int x=std::clamp<LONG>(GET_X_LPARAM(l),track.left,track.right);
            const int value=MulDiv(x-track.left,mediaSliderMax,width(track));
            const auto target=app.mediaSeekTarget(value);
            SendMessageW(hwnd,TBM_SETPOS,TRUE,mediaSliderValue(target,app.snapshot.media.length));
            app.updateMediaProgress();
        };
        if(msg==WM_LBUTTONDOWN||msg==WM_LBUTTONDBLCLK){
            if(IsWindowEnabled(hwnd)){
                SetFocus(hwnd);
                SetCapture(hwnd);
                if(GetCapture()==hwnd)moveThumb();
            }
            return 0;
        }
        if((msg==WM_MOUSEMOVE||msg==WM_LBUTTONUP)&&GetCapture()==hwnd){
            moveThumb();
            if(msg==WM_LBUTTONUP){
                app.commitMediaSeek();
                ReleaseCapture();
            }
            return 0;
        }
        if(msg==WM_CANCELMODE&&GetCapture()==hwnd)ReleaseCapture();
    }
    const auto result=DefSubclassProc(hwnd,msg,w,l);
    if(msg==TBM_SETPOS||msg==WM_LBUTTONDOWN||(msg==WM_MOUSEMOVE&&(w&MK_LBUTTON))||msg==WM_LBUTTONUP||
       msg==WM_KEYDOWN||msg==WM_SETFOCUS||msg==WM_KILLFOCUS||msg==WM_UPDATEUISTATE||msg==WM_ENABLE)
        InvalidateRect(hwnd,nullptr,FALSE);
    return result;
}
LRESULT CALLBACK App::scrollSkin(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR key,DWORD_PTR) {
    if(msg==WM_MOUSEWHEEL){
        const auto current=SendMessageW(hwnd,LB_GETTOPINDEX,0,0);
        const auto count=SendMessageW(hwnd,LB_GETCOUNT,0,0);
        if(count>0){
            const auto next=std::clamp(current-GET_WHEEL_DELTA_WPARAM(w)/WHEEL_DELTA*2,0LL,count-1);
            SendMessageW(hwnd,LB_SETTOPINDEX,next,0);
        }
        return 0;
    }
    if(msg==WM_NCDESTROY)RemoveWindowSubclass(hwnd,scrollSkin,key);
    const auto result=DefSubclassProc(hwnd,msg,w,l);
    if(msg==LB_ADDSTRING||msg==LB_RESETCONTENT||msg==WM_SIZE)ShowScrollBar(hwnd,SB_VERT,FALSE);
    return result;
}
void App::hideTip(Tooltip& tip) {
    if(tip.window&&IsWindowVisible(tip.window))ShowWindow(tip.window,SW_HIDE);
    tip.surface.hide();
}
void App::syncTip(Tooltip& tip) {
    if(!tip.window||!IsWindowVisible(tip.window))return;
    tip.glass=SetLayeredWindowAttributes(tip.window,paintKey,0,LWA_COLORKEY)&&
        tip.surface.sync(tip.window,p(11),p(7),materialFor(true));
    if(!tip.glass)tip.surface.hide();
    InvalidateRect(tip.window,nullptr,FALSE);
}
void App::placeTip(Tooltip& tip,int centerX,int y,int maxWidth) {
    const int margin=p(9);
    const int textWidth=std::max(ui::textWidth(tip.lines[0],smallFont),ui::textWidth(tip.lines[1],smallFont));
    const int w=std::min({maxWidth,width(screen.rcMonitor)-2*margin,
        std::clamp(textWidth+p(24),p(56),p(290))});
    if(tip.lines[0].empty()||w<=0)return;
    if(!tip.window){
        tip.window=window(tipClass,L"",WS_POPUP,WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TOPMOST|WS_EX_TRANSPARENT|WS_EX_LAYERED);
        if(!tip.window)return;
    }
    const int h=p(tooltipHeight+(tip.lines[1].empty()?0:19));
    const int x=std::clamp(centerX-w/2,static_cast<int>(screen.rcMonitor.left)+margin,
        static_cast<int>(screen.rcMonitor.right)-w-margin);
    RECT old{},next{x,y,x+w,y+h};
    if(IsWindowVisible(tip.window)&&GetWindowRect(tip.window,&old)&&EqualRect(&old,&next)){
        InvalidateRect(tip.window,nullptr,FALSE);
        return;
    }
    crop(tip.window,w,h,p(11));
    SetWindowPos(tip.window,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    syncTip(tip);
}
void App::requestRadios() {
    if(!async)return;
    std::thread([state=async,display=monitor]{
        try {
            winrt::init_apartment();
            auto read=readRadioStatus();
            read.brightness=monitorBrightness(display);
            {std::lock_guard lock(state->mutex);state->radio=std::move(read);if(state->owner)PostMessageW(state->owner,radiosReady,0,0);}
            winrt::uninit_apartment();
        } catch (...) {}
    }).detach();
}
int App::listItemHeight(int id) const {
    if(id==detail+40)return 76;
    if(id==detail+41||id==setting+93)return 56;
    if(id==setting+91)return 52;
    if(id==detail+42||id==detail+43)return 43;
    return 34;
}
void App::drawList(const DRAWITEMSTRUCT& item,HWND parent) {
    const auto& c=palette();
    RECT r=item.rcItem;
    const bool selected=(item.itemState&ODS_SELECTED)!=0;
    const auto id=static_cast<int>(item.CtlID);
    const bool search=id==setting+91,notification=id==detail+40,wall=id==detail+41||id==setting+93;
    ui::fill(item.hDC,r,parent==bar?(barGlass?paintKey:c.base):
        parent==tool&&toolType==Tool::settings?c.card:c.base);
    if(item.itemID==static_cast<UINT>(-1))return;
    std::wstring name,secondary;
    ui::Glyph glyph=ui::Glyph::folder;
    HICON iconValue=nullptr;
    auto at=static_cast<size_t>(item.itemID);
    if(search&&at<results.size()){
        const auto& row=results[at];name=row.name;
        switch(row.kind){
        case AppKind::application: secondary=L"アプリケーション";glyph=Glyph::apps;break;
        case AppKind::settings: secondary=L"Windows 設定";glyph=Glyph::settings;break;
        case AppKind::file: secondary=L"ファイル";glyph=Glyph::folder;break;
        }
        if(row.kind!=AppKind::settings)iconValue=icon(row.target);
    } else if(notification&&at<visibleNotices.size()){
        const auto& notice=visibleNotices[at];name=notice.app;
        secondary=notice.title;
        glyph=Glyph::bell;
        if(!notice.source.empty())iconValue=icon(L"shell:AppsFolder\\"+notice.source);
        FILETIME utc{static_cast<DWORD>(notice.time),static_cast<DWORD>(static_cast<unsigned long long>(notice.time)>>32)},local{};
        SYSTEMTIME value{};
        if(FileTimeToLocalFileTime(&utc,&local)&&FileTimeToSystemTime(&local,&value)){
            wchar_t time[24]{};swprintf_s(time,L"%02u:%02u",value.wHour,value.wMinute);
            name+=L"   ·   ";name+=time;
        }
    } else if(wall&&at<cfg.gallery.size()){
        const auto& path=cfg.gallery[at];name=filename(path);
        secondary=isVideo(path)?L"動画":L"静止画";glyph=isVideo(path)?Glyph::play:Glyph::wallpaper;
        if(thumbs)thumbs->request(path);
        if(path==cfg.video||path==cfg.image)secondary+=L"  ·  使用中";
    } else {
        const auto length=SendMessageW(item.hwndItem,LB_GETTEXTLEN,item.itemID,0);
        if(length>=0&&length<=32768){
            name.resize(static_cast<size_t>(length)+1);
            SendMessageW(item.hwndItem,LB_GETTEXT,item.itemID,reinterpret_cast<LPARAM>(name.data()));
            name.resize(static_cast<size_t>(length));
        }
        glyph=id==detail+42?Glyph::sound:id==detail+43?Glyph::apps:Glyph::controls;
        if(id==detail+43&&at<audio.size())iconValue=icon(audio[at].path);
    }
    InflateRect(&r,-p(3),-p(3));
    const bool cardRow=selected||notification||wall||search;
    if(cardRow)ui::card(item.hDC,r,p(11),selected?c.hover:c.card,
       selected?c.focus:notification?c.line:CLR_INVALID);
    const int ix=r.left+p(12),iy=r.top+(height(r)-p(22))/2;
    bool thumb=false;
    if(wall&&thumbs&&at<cfg.gallery.size()){
        thumb=thumbs->draw(item.hDC,{r.left+p(6),r.top+p(5),r.left+p(81),r.bottom-p(5)},cfg.gallery[at]);
    }
    if(thumb){}
    else if(iconValue)DrawIconEx(item.hDC,ix,iy,iconValue,p(22),p(22),0,nullptr,DI_NORMAL);
    else ui::icon(item.hDC,glyph,symbolAt(ix,iy,p(22)),c.accent);
    RECT headingBox{r.left+p(thumb?93:45),r.top,r.right-p(15),r.bottom};
    if(secondary.empty())surfaceText(item.hDC,name,headingBox,font,c.text);
    else {
        headingBox.top+=p(notification?3:4);headingBox.bottom=headingBox.top+p(23);
        surfaceText(item.hDC,name,headingBox,bold,c.text);
        RECT meta{headingBox.left,headingBox.bottom,r.right-p(26),headingBox.bottom+p(17)};
        surfaceText(item.hDC,secondary,meta,smallFont,c.quiet);
        if(notification){
            const auto& notice=visibleNotices[at];
            RECT body{meta.left,meta.bottom,r.right-p(12),r.bottom};
            surfaceText(item.hDC,notice.body,body,smallFont,c.quiet);
        }
    }
    if(search&&selected)ui::icon(item.hDC,Glyph::chevron,symbolAt(r.right-p(26),iy+p(2),p(17)),c.accent);
}
void App::audioChanged(HWND ctrl) {
    if(!ctrl||!IsWindow(ctrl))return;
    const auto value=SendMessageW(ctrl,TBM_GETPOS,0,0);
    if(GetDlgCtrlID(ctrl)==detail+31){
        const float level=static_cast<float>(value)/100;float actual{};bool muted{};
        if(FAILED(defaultVolume(actual,muted,&level)))return;
    }
    if(GetDlgCtrlID(ctrl)==detail+32&&list){
        const auto at=SendMessageW(list,LB_GETCURSEL,0,0);
        if(at>=0&&static_cast<size_t>(at)<audio.size()){
            const float level=static_cast<float>(value)/100;
            if(SUCCEEDED(audio[at].control->SetMasterVolume(level,nullptr)))audio[at].volume=level;
        }
    }
    if(GetDlgCtrlID(ctrl)==detail+33&&async){
        std::thread([state=async,display=monitor,target=static_cast<int>(value)]{
            const auto verified=monitorBrightness(display,target);
            std::lock_guard lock(state->mutex);
            if(verified>=0)state->radio.brightness=verified;
            if(state->owner)PostMessageW(state->owner,radiosReady,1,0);
        }).detach();
    }
    InvalidateRect(dropdown,nullptr,FALSE);
}
void App::drawMediaDetails(HDC dc,RECT area) {
    const auto c=palette();
    const auto& media=snapshot.media;
    const int x=p(20),y=p(44)-dropdownInset(),side=p(80);
    const auto artArea=symbolAt(x,y,side);
    if(art)drawArtwork(dc,artArea);
    else{
        ui::card(dc,artArea,std::max(p(5),side/8),c.card);
        const int iconSide=side*2/5;
        ui::icon(dc,Glyph::music,symbolAt(x+(side-iconSide)/2,y+(side-iconSide)/2,iconSide),c.accent);
    }
    const int titleX=x+side+p(18),titleY=p(47)-dropdownInset();
    const auto caption=media.title.empty()?L"再生中のメディアがありません":media.title;
    surfaceText(dc,caption,{titleX,titleY,area.right-p(18),titleY+p(35)},heading,c.text);
    if(!media.title.empty()){
        const int artistY=titleY+p(34);
        surfaceText(dc,media.artist.empty()?media.app:media.artist,{titleX,artistY,area.right-p(18),artistY+p(22)},
            font,c.quiet);
    }
}
void App::drawPanelContent(HDC dc,RECT area) {
    const auto& c=palette();
    auto text=[&](std::wstring_view value,int x,int y,int w,int h,HFONT f,COLORREF tint) {
        surfaceText(dc,value,dropdownContent({p(x),p(y),std::min(area.right-p(12),static_cast<LONG>(p(x+w))),p(y+h)}),f,tint);
    };
    auto section=[&](Glyph mark,std::wstring_view headingText,std::wstring_view description={}) {
        ui::icon(dc,mark,dropdownContent(symbolAt(p(22),p(53),p(20))),c.accent);
        text(headingText,50,47,340,31,heading,c.text);
        if(!description.empty())text(description,22,79,390,25,smallFont,c.quiet);
    };
    if(panel==Panel::control){
        if(controlPage==ControlPage::overview){
            const auto brightness=GetDlgItem(dropdown,detail+33);
            const int outputTop=controlVolumeTop+controlRowStep*(brightness?2:1);
            text(L"コントロール",20,45,290,30,heading,c.text);
            const auto levelRow=[&](int top,Glyph glyph,const wchar_t* label,HWND level){
                ui::card(dc,dropdownContent({p(controlRowLeft),p(top),p(controlRowRight),p(top+controlRowHeight)}),p(12),c.card);
                ui::icon(dc,glyph,dropdownContent(symbolAt(p(36),p(top+14),p(17))),c.quiet);
                text(label,62,top,48,controlRowHeight,font,c.text);
                const auto value=level&&IsWindowEnabled(level)?std::to_wstring(SendMessageW(level,TBM_GETPOS,0,0))+L"%":L"—";
                text(value,113,top,36,controlRowHeight,smallFont,c.quiet);
            };
            levelRow(controlVolumeTop,Glyph::sound,L"音量",slider);
            if(brightness)levelRow(controlVolumeTop+controlRowStep,Glyph::brightness,L"明るさ",brightness);
            ui::card(dc,dropdownContent({p(controlRowLeft),p(outputTop),p(controlRowRight),p(outputTop+81)}),p(12),c.card);
            ui::fill(dc,dropdownContent({p(37),p(outputTop+40),p(392),p(outputTop+40)+1}),c.line);
            if(!radio.battery.empty()){
                ui::icon(dc,Glyph::battery,dropdownContent(symbolAt(p(23),p(outputTop+89),p(16))),c.quiet);
                text(radio.battery,48,outputTop+84,190,28,smallFont,c.quiet);
            }
        }else{
            const auto caption=controlPage==ControlPage::mixer?L"アプリ別の音量":controlPage==ControlPage::output?L"オーディオ出力":
                controlPage==ControlPage::network?radio.networkName():L"Bluetooth";
            text(caption,69,51,322,31,heading,c.text);
            if(controlPage==ControlPage::mixer&&audio.empty())text(L"現在の出力にアプリ セッションはありません。",24,113,380,32,font,c.quiet);
            if(controlPage==ControlPage::network||controlPage==ControlPage::radio){
                const bool network=controlPage==ControlPage::network;
                ui::card(dc,dropdownContent({p(21),p(105),p(403),p(186)}),p(14),c.card,c.line);
                const auto glyph=network?networkGlyph(radio):Glyph::bluetooth;
                ui::icon(dc,glyph,dropdownContent(symbolAt(p(42),p(128),p(28))),c.accent);
                text(network?radio.networkStatus():radio.bluetooth,86,123,280,39,heading,c.text);
            }
        }
    }
    if(panel==Panel::media){
        const auto& m=snapshot.media;
        text(m.length>0?mediaLength(mediaPosition()):L"—",19,185,46,24,mono,c.quiet);
        text(m.length>0?mediaLength(m.length):L"—",345,185,49,24,mono,c.quiet);
        if(!slider)
            ui::progress(dc,dropdownContent({p(69),p(194),p(332),p(199)}),mediaSliderValue(mediaPosition(),m.length)/10,c,false);
    }
    if(panel==Panel::notice){
        section(Glyph::bell,L"通知センター",snapshot.notificationEnabled&&snapshot.access==1?
            std::to_wstring(history?snapshot.recent.size():snapshot.notices.size())+L" 件":L"通知の表示はオンにしたときに始まります。");
        if(!snapshot.notificationEnabled)text(L"許可した Windows 通知をこのデバイスで表示します。",22,112,410,28,font,c.text);
        else if(snapshot.access!=1)text(L"Windows の通知アクセスを確認してください。",22,112,410,28,font,c.text);
        else if(visibleNotices.empty())text(L"ここに表示する通知はありません。",22,129,420,30,font,c.quiet);
    }
    if(panel==Panel::wallpaper)section(Glyph::wallpaper,L"壁紙",status.empty()?L"最近使った壁紙":status);
    if(panel==Panel::fresh){
        ui::card(dc,{p(12),p(12),p(45),p(45)},p(10),c.card,c.line);
        ui::icon(dc,Glyph::bell,symbolAt(p(20),p(20),p(17)),c.accent);
        text(newest.app,55,9,255,20,smallFont,c.accent);
        text(newest.title,55,29,255,24,bold,c.text);
        text(newest.body,55,54,255,25,font,c.quiet);
    }
}

void App::updateSpectrumActivity() {
    const auto& media=snapshot.media;
    const bool active=media.playing&&!media.title.empty()&&IsWindowVisible(barItems[2].button)&&animationsEnabled();
    if(active==spectrumActive)return;
    spectrumActive=active;
    spectrum.setEnabled(active);
    if(active)SetTimer(bar,spectrumTimer,33,nullptr);
    else {KillTimer(bar,spectrumTimer);refreshSpectrum();}
}

void App::refreshSpectrum() {
    const auto current=spectrumActive?spectrum.levels():SpectrumLevels{};
    if(current==spectrumLevels)return;
    spectrumLevels=current;
    const auto button=barItems[2].button;
    RECT bounds{};
    if(GetClientRect(button,&bounds)){
        bounds.left=bounds.right-p(29);
        InvalidateRect(button,&bounds,FALSE);
    }
}

void App::drawSpectrum(HDC dc,RECT bounds) {
    const auto& c=palette();
    const int middle=height(bounds)/2,start=bounds.right-p(27);
    for(size_t i=0;i<spectrumLevels.size();++i){
        const int column=start+p(4*static_cast<int>(i));
        const int barHeight=p(3+static_cast<int>(spectrumLevels[i]));
        ui::card(dc,{column,middle-barHeight/2,column+p(2),middle+(barHeight+1)/2},p(1),
            spectrumLevels[i]?c.accent:c.quiet);
    }
}

void App::openRoute(unsigned route) {
    if(route>=13&&route<13+pages.size()){
        page=static_cast<int>(route-13);
        if(tool&&toolType==Tool::settings)buildTool();
        else showTool(Tool::settings);
        return;
    }
    if(route==1){showTool(Tool::settings);return;}
    if(route==2){showTool(Tool::search);return;}
    if(route==3){showTool(Tool::apps);return;}
    if(route==11){page=4;showTool(Tool::settings);return;}
    if(route==12){
        dockForced=true;insideAt=ticks();dockVisibleUntil=insideAt+4200;refreshDockVisibility();
        return;
    }
    if(tool)DestroyWindow(tool);
    Panel next=Panel::closed;
    switch(route){
    case 4:case 10:next=Panel::control;break;
    case 5:next=Panel::media;break;
    case 6:next=Panel::notice;break;
    case 7:next=Panel::wallpaper;break;
    case 8:next=Panel::weather;break;
    case 9:next=Panel::monitor;break;
    case 27:next=Panel::calendar;break;
    default:return;
    }
    setPanel(next,next==Panel::monitor?4:0,route==10?ControlPage::mixer:ControlPage::overview);
}
