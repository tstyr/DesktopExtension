namespace {
bool matchesSearch(std::wstring_view text,const std::wstring& query) {
    return query.empty()||FindNLSStringEx(LOCALE_NAME_USER_DEFAULT,FIND_FROMSTART|NORM_IGNORECASE,text.data(),
        static_cast<int>(text.size()),query.c_str(),static_cast<int>(query.size()),nullptr,nullptr,nullptr,0)>=0;
}
}
void App::positionGrid() {
    RECT area{};GetClientRect(tool,&area);
    const int availableWidth=std::max(1,width(area)-2*p(gridInset));
    const int availableHeight=std::max(1,height(area)-p(gridTop)-p(48));
    gridColumns=std::clamp(availableWidth/std::max(1,p(98)),1,6);
    const int rows=std::clamp(availableHeight/std::max(1,p(82)),1,4);
    const int rowHeight=std::min(p(110),availableHeight/rows);
    for(int row=0;row<rows;++row){
        for(int col=0;col<gridColumns;++col){
            const int at=row*gridColumns+col;
            auto tile=child(tool,L"BUTTON",L"",gridItemId+at,0,0,0,0,BS_OWNERDRAW|WS_TABSTOP,false);
            SetWindowSubclass(tile,buttonSkin,1,reinterpret_cast<DWORD_PTR>(this));
            const int left=availableWidth*col/gridColumns,right=availableWidth*(col+1)/gridColumns;
            SetWindowPos(tile,nullptr,p(gridInset)+left,p(gridTop)+row*rowHeight,right-left,rowHeight,
                SWP_NOZORDER|SWP_NOACTIVATE);
            gridButtons.push_back(tile);
            toolChildren.push_back(tile);
        }
    }
}
void App::filterGrid() {
    if(gridButtons.empty())return;
    gridWheelRemainder=0;
    const auto query=windowText(find);
    if(query!=latestSearch)gridPage=0;
    latestSearch=query;
    const auto folder=gridFolders.empty()?std::wstring{}:gridFolders.back().item.target;
    const auto prefix=folder+L"\\";
    gridMatches.clear();
    {
        std::lock_guard lock(index.mutex);
        indexReady=index.ready;
        for(const auto& item:index.menu){
            const bool inFolder=equal(item.group,folder);
            const bool inSubfolder=!query.empty()&&(folder.empty()||
                (item.group.size()>prefix.size()&&equal(item.group.substr(0,prefix.size()),prefix)));
            if((inFolder||inSubfolder)&&matchesSearch(item.name,query))gridMatches.push_back(item);
        }
    }
    showGridPage();
}
void App::showGridPage(int offset) {
    const auto pageSize=gridButtons.size();
    if(!pageSize)return;
    const int pageCount=std::max(1,static_cast<int>((gridMatches.size()+pageSize-1)/pageSize));
    const int nextPage=std::clamp(gridPage+offset,0,pageCount-1);
    if(offset&&nextPage==gridPage)return;
    gridPage=nextPage;
    const auto first=static_cast<size_t>(gridPage)*pageSize;
    const auto last=std::min(first+pageSize,gridMatches.size());
    results.assign(gridMatches.begin()+first,gridMatches.begin()+last);
    const auto focus=GetFocus();
    constexpr UINT visibilityFlags=SWP_NOMOVE|SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOREDRAW;
    for(size_t at=0;at<pageSize;++at){
        const auto tile=gridButtons[at];
        if(at<results.size()){
            if(windowText(tile)!=results[at].name)SetWindowTextW(tile,results[at].name.c_str());
            if(!IsWindowVisible(tile))SetWindowPos(tile,nullptr,0,0,0,0,visibilityFlags|SWP_SHOWWINDOW);
            InvalidateRect(tile,nullptr,FALSE);
        }else if(IsWindowVisible(tile)){
            if(focus==tile)SetFocus(find);
            RECT exposed{};
            GetWindowRect(tile,&exposed);
            MapWindowPoints(nullptr,tool,reinterpret_cast<POINT*>(&exposed),2);
            SetWindowPos(tile,nullptr,0,0,0,0,visibilityFlags|SWP_HIDEWINDOW);
            InvalidateRect(tool,&exposed,FALSE);
        }
    }
    const auto back=GetDlgItem(tool,setting+95), previous=GetDlgItem(tool,setting+96),
        indicator=GetDlgItem(tool,setting+97), next=GetDlgItem(tool,setting+99);
    const bool inFolder=!gridFolders.empty();
    if((IsWindowVisible(back)!=FALSE)!=inFolder)ShowWindow(back,inFolder?SW_SHOWNA:SW_HIDE);
    if((focus==previous&&gridPage==0)||(focus==next&&gridPage==pageCount-1))SetFocus(find);
    if((IsWindowEnabled(previous)!=FALSE)!=(gridPage>0))EnableWindow(previous,gridPage>0);
    if((IsWindowEnabled(next)!=FALSE)!=(gridPage+1<pageCount))EnableWindow(next,gridPage+1<pageCount);
    const auto pageLabel=std::to_wstring(gridPage+1)+L" / "+std::to_wstring(pageCount);
    if(windowText(indicator)!=pageLabel)SetWindowTextW(indicator,pageLabel.c_str());
    // Filtering or entering a folder can change the title and the empty state.
    if(!offset)InvalidateRect(tool,nullptr,FALSE);

    {
        std::lock_guard lock(index.mutex);
        index.pending.clear();
        const auto queue=[&](size_t start,size_t end){
            for(auto at=start;at<end;++at){
                const auto& entry=gridMatches[at];
                if(entry.kind==AppKind::folder)continue;
                if(index.images.contains(entry.target)){
                    std::erase(index.cachedOrder,entry.target);
                    index.cachedOrder.push_back(entry.target);
                }else index.pending.push_back(entry.target);
            }
        };
        queue(first,last);
        queue(last,std::min(last+pageSize,gridMatches.size()));
        if(first>=pageSize)queue(first-pageSize,first);
    }
    index.work.notify_one();
}
void App::showGridLocation(int targetPage,std::wstring query) {
    gridPage=targetPage;
    // Updating the edit box synchronously filters the grid through EN_CHANGE.
    latestSearch=std::move(query);
    if(windowText(find)!=latestSearch)SetWindowTextW(find,latestSearch.c_str());
    else filterGrid();
    SetFocus(find);
}
void App::openGridItem(size_t at) {
    if(at>=results.size())return;
    const auto item=results[at];
    if(item.kind==AppKind::folder){
        // A search can reach a folder several levels below the current view.
        const auto current=gridFolders.empty()?std::wstring{}:gridFolders.back().item.target;
        std::vector<GridFolder> opened{{item}};
        auto parent=item.group;
        if(!equal(parent,current)){
            std::lock_guard lock(index.mutex);
            while(!parent.empty()&&!equal(parent,current)){
                const auto found=std::find_if(index.menu.begin(),index.menu.end(),[&](const AppItem& entry){
                    return entry.kind==AppKind::folder&&equal(entry.target,parent);
                });
                if(found==index.menu.end())break;
                opened.push_back({*found});
                parent=found->group;
            }
        }
        opened.back().parentPage=gridPage;
        opened.back().parentQuery=latestSearch;
        for(auto folder=opened.rbegin();folder!=opened.rend();++folder)gridFolders.push_back(std::move(*folder));
        showGridLocation(0,{});
        return;
    }
    std::erase_if(recentApps,[&](const auto& prior){return equal(prior.target,item.target);});
    recentApps.insert(recentApps.begin(),item);
    if(recentApps.size()>8)recentApps.pop_back();
    launchTarget(item.target);
    closeTool();
}
void App::leaveGridFolder() {
    if(gridFolders.empty())return;
    const int parentPage=gridFolders.back().parentPage;
    auto parentQuery=std::move(gridFolders.back().parentQuery);
    gridFolders.pop_back();
    showGridLocation(parentPage,std::move(parentQuery));
}
void App::drawGridItem(const DRAWITEMSTRUCT& item) {
    auto r=item.rcItem;
    const auto c=palette();
    ui::fill(item.hDC,r,c.base);
    const auto at=static_cast<size_t>(item.CtlID-gridItemId);
    if(at>=results.size())return;
    const bool hover=GetPropW(item.hwndItem,buttonHover)!=nullptr;
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    const bool focus=(item.itemState&ODS_FOCUS)&&!(SendMessageW(tool,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS);
    if(hover||pressed||focus){
        InflateRect(&r,-p(3),-p(3));
        ui::card(item.hDC,r,p(ui::cardRadius),pressed?c.hover:c.raised,focus?c.focus:CLR_INVALID);
        r=item.rcItem;
    }
    const auto& entry=results[at];
    const int size=std::max(1,std::min({p(54),width(r)-p(14),height(r)-p(28)}));
    const auto area=symbolAt(r.left+(width(r)-size)/2,r.top+std::max(0,(height(r)-size-p(21))/2),size);
    std::shared_ptr<const DockImages::Image> image;
    if(entry.kind!=AppKind::folder){
        std::lock_guard lock(index.mutex);
        if(const auto found=index.images.find(entry.target);found!=index.images.end())image=found->second;
    }
    if(!image||!DockImages::draw(item.hDC,area,*image)){
        RECT glyph=area;
        InflateRect(&glyph,-size/6,-size/6);
        ui::icon(item.hDC,entry.kind==AppKind::folder?Glyph::folder:Glyph::apps,glyph,c.accent);
    }
    ui::label(item.hDC,entry.name,{r.left+p(6),area.bottom+p(3),r.right-p(6),area.bottom+p(24)},font,c.text,
        DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
}
