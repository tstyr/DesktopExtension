namespace {
std::chrono::year_month_day localDate() {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    return std::chrono::year{time.wYear}/time.wMonth/time.wDay;
}

std::wstring monthCaption(std::chrono::year_month month) {
    return std::to_wstring(int(month.year()))+L"年 "+std::to_wstring(unsigned(month.month()))+L"月";
}

unsigned firstWeekday() {
    DWORD mondayBased=6;
    if(!GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT,LOCALE_IFIRSTDAYOFWEEK|LOCALE_RETURN_NUMBER,
        reinterpret_cast<wchar_t*>(&mondayBased),sizeof(mondayBased)/sizeof(wchar_t)))return 0;
    return (mondayBased+1)%7;
}
}

void App::changeCalendarMonth(int direction) {
    if(direction){
        calendarMonth+=std::chrono::months{direction};
    }else{
        const auto today=localDate();
        calendarMonth=today.year()/today.month();
    }
    SetWindowTextW(dropdown,(L"DesktopExtension カレンダー "+monthCaption(calendarMonth)).c_str());
    InvalidateRect(dropdown,nullptr,FALSE);
}

void App::drawCalendar(HDC dc,RECT area) {
    using namespace std::chrono;
    const auto c=palette();
    const auto today=localDate();
    const auto weekStart=firstWeekday();
    const sys_days monthStart{calendarMonth/1};
    const auto offset=(weekday{monthStart}.c_encoding()+7-weekStart)%7;
    const auto first=monthStart-days{offset};
    constexpr std::array<std::wstring_view,7> weekdays{L"日",L"月",L"火",L"水",L"木",L"金",L"土"};

    surfaceText(dc,monthCaption(calendarMonth),{p(19),p(14),area.right-p(98),p(45)},heading,c.text);
    const int left=p(18),span=std::max(0,width(area)-2*left);
    const auto gridCell=[&](int column,int row){
        const int y=row<0?p(58):p(87+row*27);
        return RECT{left+span*column/7,y,left+span*(column+1)/7,y+p(25)};
    };
    const auto centered=[&](std::wstring_view text,RECT cell,HFONT face,COLORREF ink){
        ui::label(dc,text,cell,face,ink,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
    };
    for(int column=0;column<7;++column)
        centered(weekdays[(weekStart+column)%7],gridCell(column,-1),smallFont,c.quiet);

    for(int daySlot=0;daySlot<42;++daySlot){
        const year_month_day date{first+days{daySlot}};
        auto cell=gridCell(daySlot%7,daySlot/7);
        const bool current=date==today;
        if(current){
            const int center=(cell.left+cell.right)/2;
            ui::card(dc,{center-p(13),cell.top,center+p(13),cell.bottom},p(12),c.accent);
        }
        const auto ink=current?(lightTheme()?c.card:c.base):date.month()==calendarMonth.month()?c.text:ui::mix(c.quiet,c.base,.30);
        centered(std::to_wstring(unsigned(date.day())),cell,current?bold:font,ink);
    }
}
