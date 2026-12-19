#include "app/app.h"

namespace dx {
namespace {
constexpr int recolorFade=220;
}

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

void App::drawGalleryButton(const ButtonPaint& paint) {
    const auto& c=paint.colors;
    const auto& r=paint.rect;
    auto dc=paint.dc;
    const auto id=paint.id;
    const auto& caption=paint.caption;
    const auto& cardBox=paint.cardBox;
    const auto isHover=paint.hover;
    const auto focused=paint.focused;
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
}
} // namespace dx
