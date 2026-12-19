#include "app/app.h"

namespace dx {
namespace {
constexpr int dockPreviewDelay=280;

std::wstring dockAppName(const std::wstring& path) {
    ComPtr<IPropertyStore> properties;
    if(SUCCEEDED(SHGetPropertyStoreFromParsingName(path.c_str(),nullptr,GPS_DEFAULT,IID_PPV_ARGS(&properties)))){
        PROPVARIANT value{};
        std::wstring name;
        if(SUCCEEDED(properties->GetValue(PKEY_FileDescription,&value))&&value.vt==VT_LPWSTR&&value.pwszVal)
            name=value.pwszVal;
        PropVariantClear(&value);
        if(!name.empty())return name;
    }
    return fs::path(path).stem().wstring();
}

double dockMagnification(int at,int hover) {
    return at==hover?1.0:0.0;
}
}

void App::refreshWindows() {
    tracker.refresh();
    std::vector<DockItem> next;
    auto add=[&](const std::wstring& exe,HWND hwnd) {
        if(exe.empty()) return;
        auto key=std::find_if(next.begin(),next.end(),[&](auto& item){return equal(item.exe,exe);});
        if(key==next.end()){
            next.push_back({exe,{},{}});
            key=std::prev(next.end());
        }
        if(hwnd&&std::find(key->windows.begin(),key->windows.end(),hwnd)==key->windows.end())
            key->windows.push_back(hwnd);
    };
    for(const auto& pin:cfg.pins)add(pin,nullptr);
    const auto pinnedCount=next.size();
    for(const auto& record:tracker.entries())add(record.path,record.hwnd);
    struct MinimizedContext { decltype(add)& insert; } context{add};
    EnumWindows([](HWND hwnd,LPARAM args)->BOOL {
        if(!IsWindowVisible(hwnd)||!IsIconic(hwnd)||GetWindow(hwnd,GW_OWNER)||
            (GetWindowLongPtrW(hwnd,GWL_EXSTYLE)&WS_EX_TOOLWINDOW))return TRUE;
        DWORD pid{},cloaked{};GetWindowThreadProcessId(hwnd,&pid);
        DwmGetWindowAttribute(hwnd,DWMWA_CLOAKED,&cloaked,sizeof(cloaked));
        if(pid!=GetCurrentProcessId()&&!cloaked){
            auto title=windowText(hwnd);
            if(!title.empty())reinterpret_cast<MinimizedContext*>(args)->insert(processPath(hwnd),hwnd);
        }
        return TRUE;
    },reinterpret_cast<LPARAM>(&context));
    // Keep surviving unpinned apps ahead of newly discovered apps, independent of window Z-order.
    auto insertion=next.begin()+pinnedCount;
    for(const auto& old:dockItems){
        const auto found=std::find_if(insertion,next.end(),[&](const auto& item){return equal(item.exe,old.exe);});
        if(found!=next.end()){
            std::rotate(insertion,found,found+1);
            ++insertion;
        }
    }
    if(next.size()>14)next.resize(14);
    const bool sameSlots=dockChildren.size()==next.size()+1&&next.size()==dockItems.size()&&
        std::equal(next.begin(),next.end(),dockItems.begin(),[](const auto& a,const auto& b){return equal(a.exe,b.exe);});
    const auto foreground=GetForegroundWindow();
    if(sameSlots){
        for(size_t i=0;i<next.size();++i){
            const auto& old=dockItems[i];
            auto& item=next[i];
            item.name=old.name;
            const bool wasActive=std::find(old.windows.begin(),old.windows.end(),dockForeground)!=old.windows.end();
            const bool isActive=std::find(item.windows.begin(),item.windows.end(),foreground)!=item.windows.end();
            if(wasActive!=isActive||old.windows.empty()!=item.windows.empty())
                InvalidateRect(dockChildren[i+1],nullptr,FALSE);
        }
    }else{
        for(auto& item:next){
            const auto old=std::find_if(dockItems.begin(),dockItems.end(),[&](const auto& entry){return equal(entry.exe,item.exe);});
            item.name=old==dockItems.end()?dockAppName(item.exe):old->name;
        }
    }
    dockForeground=foreground;
    dockItems=std::move(next);
    if(!sameSlots){
        hoverDock(-1);
        magnifyStart=0;
        magnification.clear();
        magnifyFrom.clear();
        for (HWND hwnd:dockChildren)DestroyWindow(hwnd);
        dockChildren.clear();
        dockChildren.push_back(button(dock,L"アプリ一覧",dockId,0,0,0));
        for(size_t i=0;i<dockItems.size();++i){
            dockChildren.push_back(button(dock,dockItems[i].name.c_str(),dockId+1+static_cast<int>(i),0,0,0));
            icon(dockItems[i].exe);
        }
        layoutDock();
    }
    policy();
    refreshDockVisibility();
    if(!sameSlots)updateDockHover();
    else if((IsWindowVisible(preview)||IsWindowVisible(dockTip.window))&&previewSource!=dockPreviewSource())
        showDockPreview();
}
void App::layoutDock() {
    if(!dock)return;
    MONITORINFO displayInfo{sizeof(displayInfo)};
    GetMonitorInfoW(monitor,&displayInfo);
    const int bottom=(shellHidden?screen.rcMonitor.bottom:displayInfo.rcWork.bottom)-p(8);
    const int count=std::max(1,static_cast<int>(dockChildren.size()));
    const int slot=std::clamp((width(screen.rcMonitor)-p(42))/count,p(25),p(58));
    const int w=2*p(11)+slot*count,h=p(67),x=screen.rcMonitor.left+(width(screen.rcMonitor)-w)/2;
    dockRect={x,bottom-h,x+w,bottom};
    SetWindowPos(dock,HWND_TOPMOST,x,bottom-h+static_cast<int>(dockOffset),w,h,SWP_NOACTIVATE|SWP_NOOWNERZORDER);
    crop(dock,w,h,p(22));
    for(int i=0;i<static_cast<int>(dockChildren.size());++i)
        SetWindowPos(dockChildren[i],nullptr,p(11)+i*slot,p(3),slot,h-p(7),SWP_NOACTIVATE|SWP_NOZORDER);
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
        } else hoverDock(-1);
        dockFrom=dockOffset;dockTo=show?0.0:static_cast<double>(p(68));dockStart=ticks();
        if(!dockMotionEnabled()||full){
            dockOffset=dockTo;dockStart=0;
            if(!show){ShowWindow(dock,SW_HIDE);dockSurface.hide();}else layoutDock();
        }else SetTimer(bar,dockTimer,10,nullptr);
        log(show?L"Dock shown":L"Dock hidden");
    }
    if(!full&&((dockOverlap&&!cfg.dockAlways)||panel!=Panel::closed))
        SetTimer(bar,edgeTimer,60,nullptr);
    else {KillTimer(bar,edgeTimer);edgeSince=0;dockForced=false;}
}
namespace {
class DockMenu {
    HMENU handle_{CreatePopupMenu()};
    HBRUSH background_{};
    std::deque<std::wstring> labels_;
public:
    explicit DockMenu(COLORREF color):background_(CreateSolidBrush(color)) {
        if(!handle_||!background_)return;
        MENUINFO style{sizeof(style)};
        style.fMask=MIM_BACKGROUND;style.hbrBack=background_;
        SetMenuInfo(handle_,&style);
    }
    ~DockMenu(){if(handle_)DestroyMenu(handle_);if(background_)DeleteObject(background_);}
    DockMenu(const DockMenu&)=delete;
    DockMenu& operator=(const DockMenu&)=delete;
    HMENU get() const{return handle_;}
    void add(UINT id,std::wstring title) {
        if(!handle_)return;
        const auto at=static_cast<UINT>(labels_.size());
        auto& value=labels_.emplace_back(std::move(title));
        MENUITEMINFOW item{sizeof(item)};
        item.fMask=MIIM_FTYPE|MIIM_ID|MIIM_DATA|MIIM_STRING;
        item.fType=MFT_OWNERDRAW;item.wID=id;
        item.dwItemData=reinterpret_cast<ULONG_PTR>(value.c_str());item.dwTypeData=value.data();
        InsertMenuItemW(handle_,at,TRUE,&item);
    }
};
}
void App::selectDock(int at) {
    closePreview();
    if(at==0){
        if(tool&&toolType==Tool::apps)closeTool();
        else showTool(Tool::apps);
        return;
    }
    if(tool&&toolType==Tool::apps)closeTool();
    if(--at<0||static_cast<size_t>(at)>=dockItems.size())return;
    auto item=dockItems[at];
    if(item.windows.empty()){launchTarget(item.exe);return;}
    if(item.windows.size()==1){activate(item.windows.front());return;}
    DockMenu menu(palette().card);
    for(size_t i=0;i<item.windows.size();++i)
        menu.add(static_cast<UINT>(1+i),windowText(item.windows[i]));
    POINT point{};GetCursorPos(&point);
    hoverDock(-1);
    dockMenuOpen=true;SetForegroundWindow(dock);
    const int choice=TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY|TPM_BOTTOMALIGN,point.x,dockRect.top,0,dock,nullptr);
    PostMessageW(dock,WM_NULL,0,0);
    dockMenuOpen=false;
    if(choice>0&&static_cast<size_t>(choice)<=item.windows.size())activate(item.windows[choice-1]);
    refreshDockVisibility();
}
void App::contextDock(int at) {
    closePreview();
    if(at==0){showTool(Tool::settings);return;}
    if(tool&&toolType==Tool::apps)closeTool();
    if(--at<0||static_cast<size_t>(at)>=dockItems.size())return;
    auto item=dockItems[at];
    auto pin=std::find_if(cfg.pins.begin(),cfg.pins.end(),[&](auto& value){return equal(value,item.exe);});
    DockMenu menu(palette().card);
    menu.add(1,pin==cfg.pins.end()?L"Dock にピン留め":L"ピン留めを外す");
    menu.add(2,L"アプリを起動");
    if(item.windows.size()==1)menu.add(3,L"ウィンドウを閉じる");
    if(pin!=cfg.pins.end()){menu.add(4,L"左へ移動");menu.add(5,L"右へ移動");}
    POINT point{};GetCursorPos(&point);
    dockMenuOpen=true;SetForegroundWindow(dock);
    const UINT choice=TrackPopupMenu(menu.get(),TPM_RETURNCMD|TPM_NONOTIFY|TPM_BOTTOMALIGN,point.x,dockRect.top,0,dock,nullptr);
    dockMenuOpen=false;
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
    dockPreviewDue=0;
    if(bar)KillTimer(bar,dockPreviewTimer);
    hideTip(dockTip);
    if(previewImage&&IsWindowVisible(previewImage))ShowWindow(previewImage,SW_HIDE);
    if(preview&&IsWindowVisible(preview))ShowWindow(preview,SW_HIDE);
    if(thumbnail){DwmUnregisterThumbnail(thumbnail);thumbnail=nullptr;}
    previewSource=nullptr;
}
HWND App::dockPreviewSource() const {
    if(dockHover<=0||static_cast<size_t>(dockHover)>dockItems.size())return nullptr;
    const auto& windows=dockItems[dockHover-1].windows;
    const auto canPreview=[](HWND hwnd){return IsWindowVisible(hwnd)&&!IsIconic(hwnd);};
    if(previewSource&&std::find(windows.begin(),windows.end(),previewSource)!=windows.end()&&canPreview(previewSource))
        return previewSource;
    const auto found=std::find_if(windows.begin(),windows.end(),canPreview);
    return found==windows.end()?nullptr:*found;
}
void App::showDockPreview() {
    if(dockHover<0||static_cast<size_t>(dockHover)>=dockChildren.size()||!dockShown||dockMenuOpen||GetCapture())return;
    RECT anchor{};
    if(!GetWindowRect(dockChildren[dockHover],&anchor))return;
    const auto source=dockPreviewSource();
    closePreview();
    if(source&&!preview)preview=window(previewClass,L"Dock プレビュー",WS_POPUP,WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST);
    if(preview&&!previewImage){
        previewImage=window(previewClass,L"Dock キャプチャ",WS_POPUP,WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW|WS_EX_TOPMOST);
        if(previewImage)SetWindowLongPtrW(previewImage,GWLP_HWNDPARENT,reinterpret_cast<LONG_PTR>(preview));
    }
    previewSource=source;
    dockTip.lines[0]=windowText(dockChildren[dockHover]);
    const int availableWidth=width(screen.rcMonitor)-2*p(9);
    const int inset=p(5),outerRadius=p(11),innerRadius=std::max(0,outerRadius-inset);
    const int w=std::min(p(244),availableWidth),imageHeight=p(116),h=imageHeight+2*inset;
    const int centerX=anchor.left+width(anchor)/2;
    RECT capture{};
    if(source&&previewImage&&w>2*inset&&SUCCEEDED(DwmRegisterThumbnail(previewImage,source,&thumbnail))){
        SIZE natural{};
        if(SUCCEEDED(DwmQueryThumbnailSourceSize(thumbnail,&natural))&&natural.cx>0&&natural.cy>0){
            const auto ratio=std::min(static_cast<double>(w-2*inset)/natural.cx,
                static_cast<double>(imageHeight)/natural.cy);
            const int iw=std::max(1,static_cast<int>(natural.cx*ratio)),ih=std::max(1,static_cast<int>(natural.cy*ratio));
            const int left=(w-iw)/2,top=inset+(imageHeight-ih)/2;
            capture={left,top,left+iw,top+ih};
            DWM_THUMBNAIL_PROPERTIES props{};
            props.dwFlags=DWM_TNP_RECTDESTINATION|DWM_TNP_VISIBLE|DWM_TNP_OPACITY;
            props.fVisible=TRUE;props.opacity=255;props.rcDestination={0,0,iw,ih};
            if(FAILED(DwmUpdateThumbnailProperties(thumbnail,&props))){
                DwmUnregisterThumbnail(thumbnail);
                thumbnail=nullptr;
            }
        }else{
            DwmUnregisterThumbnail(thumbnail);
            thumbnail=nullptr;
        }
    }
    if(!thumbnail){
        placeTip(dockTip,centerX,anchor.top-p(tooltipHeight)-p(13),availableWidth);
        return;
    }
    const int x=std::clamp(centerX-w/2,static_cast<int>(screen.rcMonitor.left)+p(9),
        static_cast<int>(screen.rcMonitor.right)-w-p(9));
    const int y=anchor.top-h-p(13);
    const int iw=width(capture),ih=height(capture);
    crop(preview,w,h,outerRadius);
    SetWindowPos(preview,HWND_TOPMOST,x,y,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    crop(previewImage,iw,ih,std::min(innerRadius,std::min(iw,ih)/2));
    SetWindowPos(previewImage,HWND_TOPMOST,x+capture.left,y+capture.top,iw,ih,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    InvalidateRect(preview,nullptr,FALSE);
    // The compositor draws the thumbnail above the host's paint surface.
    const int labelY=y+std::max(p(5),static_cast<int>(capture.bottom)-p(5)-p(tooltipHeight));
    placeTip(dockTip,x+w/2,labelY,w-p(16));
}
void App::drawDock(HDC dc,RECT rect) {
    fill(dc,rect,dockGlass?paintKey:palette().base);
    if(!dockGlass)rounded(dc,rect,p(24),palette().line,true);
}
bool App::dockMotionEnabled() const {
    BOOL animation=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animation,0);
    return animation&&!cfg.reduceMotion;
}
void App::updateDockHover() {
    int at=-1;
    POINT point{};
    if(!exiting&&dockShown&&!dockMenuOpen&&GetCursorPos(&point)){
        const auto hit=WindowFromPoint(point);
        if(hit&&(hit==dock||GetParent(hit)==dock||dockSurface.isInputWindow(hit))){
            // Not ChildWindowFromPointEx: the see-through part of an item counts as outside the Dock there.
            if(const auto child=childAt(dock,point)){
                const int slot=GetDlgCtrlID(child)-dockId;
                if(slot>=0&&static_cast<size_t>(slot)<dockChildren.size()&&dockChildren[slot]==child)
                    at=slot;
            }
        }
    }
    hoverDock(at);
}
void App::hoverDock(int at) {
    if(at==dockHover)return;
    closePreview();
    const auto old=dockHover;
    dockHover=at;
    if(old>=0)InvalidateRect(dockChildren[old],nullptr,FALSE);
    if(at>=0){
        InvalidateRect(dockChildren[at],nullptr,FALSE);
        dockPreviewDue=ticks()+dockPreviewDelay;
        SetTimer(bar,dockPreviewTimer,dockPreviewDelay,nullptr);
    }
    if(magnification.size()!=dockChildren.size())magnification.assign(dockChildren.size(),0);
    if(full||!dockMotionEnabled()){
        magnifyStart=0;
        for(size_t i=0;i<magnification.size();++i){
            const auto target=dockMagnification(static_cast<int>(i),at);
            if(magnification[i]==target)continue;
            magnification[i]=target;
            InvalidateRect(dockChildren[i],nullptr,FALSE);
        }
        return;
    }
    if(at>=0){
        // A new hover keeps only its own icon enlarged during the transition.
        for(size_t i=0;i<magnification.size();++i){
            if(i==static_cast<size_t>(at)||magnification[i]==0)continue;
            magnification[i]=0;
            InvalidateRect(dockChildren[i],nullptr,FALSE);
        }
    }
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
            const double ending=dockMagnification(static_cast<int>(i),dockHover);
            const auto value=magnifyFrom[i]+(ending-magnifyFrom[i])*blend;
            if(std::abs(value-magnification[i])>.009||(age>=ui::hoverDuration&&value!=magnification[i])){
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
    const auto ownParent=GetParent(item.hwndItem);
    const bool onBar=parent==bar,onDropdown=parent==dropdown,onDock=parent==dock,onTool=parent==tool;
    const bool onSettingsBody=onTool&&ownParent==settingsBody.window;
    const bool isNav=onTool&&id>=nav&&id<nav+static_cast<int>(pages.size());
    const bool selected=isNav&&id==nav+page;
    const bool isHover=onDock?id-dockId==dockHover:
        tracksButtonHover(item.hwndItem)&&GetPropW(item.hwndItem,buttonHover)!=nullptr;
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    const bool focused=(item.itemState&ODS_FOCUS)&&!(item.itemState&ODS_NOFOCUSRECT)&&
        !(SendMessageW(item.hwndItem,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    const bool disabled=(item.itemState&ODS_DISABLED)!=0;
    const auto tint=disabled?c.quiet:c.text;
    const bool controlRow=onDropdown&&panel==Panel::control&&controlPage==ControlPage::overview&&
        (id==detail+8||id==detail+9||id==detail+17);
    const bool sample=onSettingsBody&&page==1&&(id==setting+6||id==setting+7);
    const auto background=controlRow||onSettingsBody&&!sample?c.card:
        (onBar&&barGlass)||(onDropdown&&dropdownGlass)||(onDock&&dockGlass)?paintKey:isNav?c.sidebar:c.base;
    const auto caption=windowText(item.hwndItem);
    if(drawTrayButton(item,parent,background,focused,pressed,isHover))return;
    ui::fill(dc,r,background);
    const auto centered=[&](Glyph glyph,int size,COLORREF color){
        ui::icon(dc,glyph,symbolAt((width(r)-size)/2,(height(r)-size)/2,size),color);
    };
    RECT cardBox=r;
    InflateRect(&cardBox,-p(2),-p(2));
    if(onDropdown&&panel==Panel::weather){
        if(isHover||pressed||focused)
            ui::card(dc,cardBox,p(9),isHover||pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        const bool arrow=id==detail+weatherEarlier||id==detail+weatherLater;
        const auto text=arrow?(id==detail+weatherEarlier?L"‹":L"›"):caption.c_str();
        ui::label(dc,text,r,arrow?heading:smallFont,disabled?ui::mix(c.quiet,c.base,.55):c.text,
            DT_CENTER|DT_VCENTER|DT_SINGLELINE);
        return;
    }
    if(onDock){
        const auto at=id-dockId;
        const auto scale=at>=0&&static_cast<size_t>(at)<magnification.size()?magnification[at]:0.0;
        const int size=std::clamp(p(ui::dockIcon)+static_cast<int>(std::lround(p(ui::dockIconHover-ui::dockIcon)*scale)),p(14),std::max(p(14),width(r)-p(3)));
        const int mid=width(r)/2,bottom=height(r)-p(2);
        if(at==0){
            const int box=std::min(p(38),width(r)-p(3));
            const int centerY=height(r)/2-p(3);
            ui::card(dc,symbolAt(mid-box/2,centerY-box/2,box),p(11),isHover?c.hover:c.card,c.line);
            const int glyph=std::min(p(20),box);
            ui::icon(dc,Glyph::grid,symbolAt(mid-glyph/2,centerY-glyph/2,glyph),c.accent);
        }else if(at>0&&static_cast<size_t>(at)<=dockItems.size()){
            const auto& app=dockItems[at-1];
            const auto iconArea=symbolAt((width(r)-size)/2,(height(r)-size)/2-p(3),size);
            if(!dockImages.draw(dc,iconArea,app.exe)){
                if(auto appIcon=icon(app.exe))DrawIconEx(dc,iconArea.left,iconArea.top,appIcon,size,size,0,nullptr,DI_NORMAL);
                else centered(Glyph::apps,p(21),c.quiet);
            }
            const bool running=!app.windows.empty();
            const bool front=std::find(app.windows.begin(),app.windows.end(),dockForeground)!=app.windows.end();
            if(running)ui::card(dc,{mid-p(front?6:2),bottom-p(4),mid+p(front?6:2),bottom},p(2),front?c.accent:c.quiet);
        }
        return;
    }
    if(onBar&&id>=1&&id<=9){
        const int top=p(3);
        cardBox.top+=top;cardBox.bottom-=top;
        const bool open=id==selectedModule;
        if(open||pressed||focused)
            ui::card(dc,cardBox,p(12),open?ui::mix(c.raised,c.accent,.10):pressed?c.hover:CLR_INVALID,
                open?c.accent:focused?c.focus:CLR_INVALID);
        auto glyph=moduleGlyphs[id-1];
        if(id==3&&!snapshot.media.title.empty()){
            const int size=p(art?20:17);
            const int left=p(7)+(p(20)-size)/2;
            const auto picture=symbolAt(left,(height(r)-size)/2,size);
            if(art)drawArtwork(dc,picture);
            else ui::icon(dc,glyph,picture,c.accent);
            surfaceText(dc,caption,{p(mediaTitleLeftInset),0,r.right-p(mediaTitleRightInset),r.bottom},font,tint);
            drawSpectrum(dc,r);
        }else if(id==4||id==5||id==9){
            ui::icon(dc,glyph,symbolAt(p(7),top+p(8),p(17)),c.accent);
            if(id==4){
                surfaceText(dc,L"CPU "+pct(metrics.cpu),{p(31),top+p(1),r.right-p(4),top+p(17)},smallFont,tint);
                surfaceText(dc,L"RAM "+pct(metrics.ram),{p(31),top+p(17),r.right-p(4),top+p(33)},smallFont,c.quiet);
            }else if(id==5){
                std::wstring extra;
                for(const auto& entry:additionalClocks)if(!entry.time.empty()){
                    if(!extra.empty())extra+=L"  ";
                    extra+=entry.time;
                }
                if(extra.empty())surfaceText(dc,clock,{p(31),0,r.right-p(4),r.bottom},mono,tint);
                else{
                    surfaceText(dc,clock,{p(31),top+p(1),r.right-p(4),top+p(17)},mono,tint);
                    surfaceText(dc,extra,{p(31),top+p(17),r.right-p(4),top+p(33)},smallFont,c.quiet);
                }
            }else surfaceText(dc,caption,{p(31),0,r.right-p(4),r.bottom},font,tint);
        }else {
            centered(glyph,p(18),id==1?c.accent:tint);
            if(id==6&&snapshot.unread){
                std::wstring count=snapshot.unread>9?L"9+":std::to_wstring(snapshot.unread);
                const RECT badge{r.right-p(19),top+p(2),r.right-p(3),top+p(16)};
                ui::card(dc,badge,p(7),c.accent);
                RECT number=badge;
                OffsetRect(&number,0,-p(1));
                ui::label(dc,count,number,smallFont,c.base,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
            }
        }
        return;
    }
    if(onTool&&id>=setting+100&&id<setting+106&&page==4){
        const auto at=static_cast<size_t>(id-setting-100);
        if(at>=galleryDisplayed.size())return;
        const auto& path=galleryDisplayed[at];
        const bool chosen=galleryChoice==static_cast<int>(at);
        ui::card(dc,cardBox,p(12),chosen||isHover?c.hover:c.card,chosen||focused?c.focus:c.line);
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
    if(sample){
        const bool chosen=GetPropW(item.hwndItem,L"DesktopExtension.SettingSelected")!=nullptr;
        const bool frost=id==setting+7;
        const int inset=p(8),outerRadius=p(ui::cardRadius);
        ui::card(dc,r,outerRadius,pressed?c.raised:isHover?c.hover:c.card,focused?c.focus:chosen?c.accent:c.line);
        const int top=r.top+inset,bottom=r.bottom-inset-p(22),middle=(r.left+r.right)/2;
        ui::card(dc,{r.left+inset,top,r.right-inset,bottom},outerRadius-inset,
            frost?c.raised:ui::mix(c.raised,c.accent,.18));
        const auto chipColor=frost?ui::mix(c.base,c.raised,.48):ui::mix(c.base,c.card,.48);
        ui::card(dc,{middle-p(31),top+p(6),middle+p(31),top+p(17)},p(6),chipColor,ui::mix(c.line,c.text,frost?.11:.32));
        ui::icon(dc,Glyph::search,symbolAt(middle-p(24),top+p(8),p(7)),c.quiet);
        ui::fill(dc,{middle-p(11),top+p(10),middle+p(19),top+p(10)+1},c.quiet);
        ui::card(dc,{middle-p(31),bottom-p(17),middle+p(31),bottom-p(4)},p(5),chipColor);
        for(int i=0;i<4;++i){
            const int x=middle+p(-23+13*i),y=bottom-p(14);
            ui::card(dc,symbolAt(x,y,p(7)),p(2),i==1?c.accent:ui::mix(c.raised,c.text,.30));
        }
        const RECT label{r.left+inset,bottom+p(4),r.right-inset,r.bottom-inset};
        const int check=p(13);
        if(chosen)ui::icon(dc,Glyph::check,
            symbolAt(label.right-check,label.top+(height(label)-check)/2,check),c.accent);
        surfaceText(dc,caption,{label.left,label.top,label.right-check-p(4),label.bottom},font,tint);
        return;
    }
    if(onSettingsBody&&GetPropW(item.hwndItem,L"DesktopExtension.SettingToggle")){
        const bool enabled=GetPropW(item.hwndItem,L"DesktopExtension.SettingOn")!=nullptr;
        const int y=(height(r)-p(21))/2,x=r.right-p(51);
        RECT toggleSpace{x-p(7),y-p(6),r.right-p(4),y+p(27)};
        if(pressed||focused)ui::card(dc,toggleSpace,p(8),pressed?c.raised:CLR_INVALID,focused?c.focus:CLR_INVALID);
        ui::card(dc,{x,y,x+p(38),y+p(21)},p(11),enabled?c.accent:c.track);
        const int knob=x+p(enabled?19:3);
        ui::card(dc,symbolAt(knob,y+p(3),p(15)),p(8),enabled?(lightTheme()?c.card:c.base):c.card);
        return;
    }
    if(onTool&&toolType==Tool::apps&&id==setting+95){
        if(isHover||pressed||focused)ui::card(dc,cardBox,p(8),c.hover,focused?c.focus:CLR_INVALID);
        centered(Glyph::back,p(17),tint);return;
    }
    if(onTool&&id==setting+98){
        if(isHover||pressed||focused)ui::card(dc,cardBox,p(8),isHover||pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
        centered(Glyph::close,p(17),tint);return;
    }
    if(isNav){
        if(selected||isHover||pressed||focused)
            ui::card(dc,cardBox,p(7),selected?ui::mix(c.hover,c.accent,.10):pressed?c.raised:CLR_INVALID,focused?c.focus:CLR_INVALID);
        ui::icon(dc,pageGlyphs[id-nav],symbolAt(p(12),(height(r)-p(17))/2,p(17)),selected?c.accent:c.quiet);
        surfaceText(dc,caption,{p(40),0,r.right-p(7),r.bottom},selected?bold:font,tint);
        return;
    }
    if(onSettingsBody){
        const bool chosen=GetPropW(item.hwndItem,L"DesktopExtension.SettingSelected")!=nullptr;
        const bool command=GetPropW(item.hwndItem,L"DesktopExtension.SettingCommand")!=nullptr;
        if(command){
            const int x=std::max(2L,r.right-p(150));
            RECT face{x,p(5),r.right-p(5),r.bottom-p(5)};
            ui::card(dc,face,p(7),isHover||pressed?c.hover:c.raised,focused?c.focus:CLR_INVALID);
            surfaceText(dc,caption,{face.left+p(10),face.top,face.right-p(22),face.bottom},smallFont,tint);
            ui::icon(dc,Glyph::chevron,symbolAt(face.right-p(19),(height(r)-p(13))/2,p(13)),c.quiet);
            return;
        }
        if(chosen||isHover||pressed||focused)
            ui::card(dc,cardBox,p(7),chosen?ui::mix(c.raised,c.accent,.10):pressed?c.raised:CLR_INVALID,focused?c.focus:CLR_INVALID);
        r.left+=p(7);r.right-=p(7);
        ui::label(dc,caption,r,chosen?bold:font,chosen?c.accent:tint,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
        return;
    }
    if(onDropdown&&id>=detail){
        const int choice=id-detail;
        if(panel==Panel::calendar&&(choice==calendarPrevious||choice==calendarNext)){
            if(isHover||pressed||focused)ui::card(dc,cardBox,p(8),isHover||pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
            centered(choice==calendarPrevious?Glyph::back:Glyph::chevron,p(15),tint);
            return;
        }
        if(panel==Panel::control&&controlPage==ControlPage::overview&&(choice==10||choice==11)){
            const bool network=choice==10;
            const auto& detailText=network?radio.networkStatus():radio.bluetooth;
            const bool active=detailText==L"接続済み"||detailText==L"オン";
            ui::card(dc,cardBox,p(12),isHover||pressed?c.hover:c.card,focused?c.focus:CLR_INVALID);
            ui::card(dc,{p(12),p(13),p(50),p(51)},p(19),active?ui::mix(c.raised,c.accent,.25):c.raised);
            const auto glyph=network?networkGlyph(radio):Glyph::bluetooth;
            ui::icon(dc,glyph,symbolAt(p(21),p(22),p(20)),active?c.accent:c.quiet);
            surfaceText(dc,caption,{p(62),p(9),r.right-p(12),p(33)},bold,tint);
            surfaceText(dc,detailText,{p(62),p(34),r.right-p(12),p(55)},smallFont,c.quiet);
            return;
        }
        if(panel==Panel::media&&choice<=3){
            if(choice==2||pressed||focused||isHover)
                ui::card(dc,cardBox,p(choice==2?24:20),choice==2?(disabled?c.card:pressed?ui::mix(c.accent,c.text,.14):c.accent):
                    pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
            centered(choice==1?Glyph::previous:choice==3?Glyph::next:snapshot.media.playing?Glyph::pause:Glyph::play,p(22),
                choice==2&&!disabled?(lightTheme()?c.card:c.base):tint);return;
        }
        if(panel==Panel::control&&controlPage==ControlPage::overview&&(choice==8||choice==13)){
            ui::card(dc,cardBox,p(18),isHover||pressed?c.hover:c.raised,focused?c.focus:CLR_INVALID);
            centered(choice==8?Glyph::sound:Glyph::settings,p(17),tint);return;
        }
        if(choice==25){
            ui::card(dc,cardBox,p(10),isHover||pressed?c.hover:c.card,focused?c.focus:c.line);
            centered(Glyph::back,p(19),tint);return;
        }
        if(panel==Panel::control&&controlPage==ControlPage::overview&&(choice==9||choice==17)){
            if(pressed||focused)ui::card(dc,cardBox,p(7),pressed?c.hover:CLR_INVALID,focused?c.focus:CLR_INVALID);
            ui::icon(dc,choice==9?Glyph::sound:Glyph::controls,symbolAt(p(12),p(10),p(17)),c.quiet);
            surfaceText(dc,caption,{p(38),0,r.right-p(34),r.bottom},font,tint);
            ui::icon(dc,Glyph::chevron,symbolAt(r.right-p(26),p(10),p(15)),c.quiet);return;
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
} // namespace dx
