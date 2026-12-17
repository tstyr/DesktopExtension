namespace {
std::wstring weatherValue(std::optional<int> value,const wchar_t* unit) {
    return value?std::to_wstring(*value)+unit:L"—";
}

std::optional<Glyph> weatherSymbol(std::optional<int> code,bool daylight=true) {
    if(!code)return {};
    if(*code<=1)return daylight?Glyph::brightness:Glyph::moon;
    if(*code==2)return daylight?Glyph::partlyCloudy:Glyph::cloud;
    if(*code==3)return Glyph::cloud;
    if(*code<=48)return Glyph::fog;
    if(*code<=67||(*code>=80&&*code<=82))return Glyph::drizzle;
    if(*code<=86)return Glyph::snow;
    return Glyph::storm;
}

std::wstring_view weatherWeekday(const std::wstring& date) {
    using namespace std::chrono;
    unsigned y{},m{},d{};
    if(swscanf_s(date.c_str(),L"%u-%u-%u",&y,&m,&d)!=3)return L"—";
    const auto day=year{static_cast<int>(y)}/m/d;
    if(!day.ok())return L"—";
    constexpr std::array names{L"日",L"月",L"火",L"水",L"木",L"金",L"土"};
    return names[weekday{sys_days{day}}.c_encoding()];
}
}

void App::drawWeather(HDC dc,RECT area) {
    const auto& c=palette();
    const bool light=lightTheme();
    const auto warm=contrast?c.text:light?RGB(163,66,20):RGB(255,171,111);
    const auto cool=contrast?c.text:light?RGB(24,91,148):RGB(135,201,250);
    const auto sun=contrast?c.text:light?RGB(150,98,19):RGB(248,196,94);
    const auto tile=ui::mix(c.card,c.base,light?.56:.42);
    const auto condition=[&](std::optional<int> code,bool day,RECT icon){
        const auto symbol=weatherSymbol(code,day);
        if(!symbol){ui::icon(dc,Glyph::minus,icon,c.quiet);return;}
        const auto color=(*symbol==Glyph::brightness||*symbol==Glyph::partlyCloudy||*symbol==Glyph::storm)?sun:
            (*symbol==Glyph::moon||*symbol==Glyph::drizzle||*symbol==Glyph::snow)?cool:c.quiet;
        ui::icon(dc,*symbol,icon,color);
    };
    const int left=p(14),right=area.right-p(14);
    ui::card(dc,{left,p(14),left+p(40),p(54)},p(12),c.card,c.line);
    condition(forecast.observation.code,forecast.observation.daylight,symbolAt(left+p(8),p(22),p(24)));
    surfaceText(dc,forecast.place.empty()?L"天気":forecast.place,{left+p(51),p(12),right,p(44)},heading,c.text);
    if(forecast.current.empty()){
        const auto message=cfg.city.empty()?L"天気の設定から市区町村を選んでください。":
            forecast.busy?L"予報を取得しています…":L"予報を取得できませんでした。";
        surfaceText(dc,message,{left+p(2),p(58),right-p(2),p(87)},font,c.quiet);
        return;
    }
    surfaceText(dc,forecast.current,{left+p(51),p(42),right,p(62)},smallFont,c.text);

    // Leave room for the footer on a short work area without changing the overall scale of the window.
    const int dataHeight=std::clamp(height(area)-p(114),1,p(294));
    const auto y=[&](int position){return p(64)+MulDiv(position-64,dataHeight,294);};
    const auto label=[&](std::wstring_view value,int x,int r,int top,int bottom,HFONT face,COLORREF color,UINT align=DT_LEFT){
        ui::label(dc,value,{x,y(top),r,y(bottom)},face,color,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|align);
    };
    const auto centeredIcon=[&](int x,int top,int size){return symbolAt(x-p(size)/2,y(top),p(size));};

    ui::card(dc,{left,y(67),right,y(186)},p(16),c.card,c.line);
    label(L"時間別予報",left+p(10),right-p(10),72,97,bold,c.text);
    const auto hourWidth=right-left-p(14);
    const auto hourCount=std::min(static_cast<int>(forecast.hours.size())+1,std::clamp(hourWidth/p(49),1,9));
    ui::icon(dc,Glyph::droplet,symbolAt(right-p(76),y(78),p(12)),cool);
    label(L"降水確率",right-p(64),right-p(10),74,96,smallFont,c.quiet,DT_RIGHT);
    for(int i=0;i<hourCount;++i){
        const int x=left+p(7)+hourWidth*i/hourCount,r=left+p(7)+hourWidth*(i+1)/hourCount;
        const auto& reading=i?forecast.hours[i-1].reading:forecast.observation;
        ui::card(dc,{x+p(2),y(101),r-p(2),y(178)},p(10),i?tile:ui::mix(tile,c.accent,.10),i?CLR_INVALID:c.line);
        label(i?std::wstring_view(forecast.hours[i-1].time):L"現在",x,r,105,122,smallFont,i?c.quiet:c.accent,DT_CENTER);
        condition(reading.code,reading.daylight,centeredIcon((x+r)/2,123,20));
        label(weatherValue(reading.temperature,L"°"),x,r,143,163,bold,c.text,DT_CENTER);
        label(weatherValue(reading.rain,L"%"),x,r,161,176,smallFont,cool,DT_CENTER);
    }

    ui::card(dc,{left,y(195),right,y(358)},p(16),c.card,c.line);
    label(L"週間予報",left+p(10),right-p(10),200,225,bold,c.text);
    label(L"最高",right-p(106),right-p(68),202,223,smallFont,warm,DT_CENTER);
    label(L"最低",right-p(59),right-p(21),202,223,smallFont,cool,DT_CENTER);
    const auto updated=(forecast.stale?L"前回 ":L"更新 ")+forecast.updated;
    if(right-left>=p(365))ui::label(dc,updated,{left+p(109),height(area)-p(37),right-p(111),height(area)-p(9)},
        smallFont,c.quiet,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_END_ELLIPSIS);
    const auto dayCount=static_cast<int>(forecast.days.size());
    if(!dayCount){label(L"週間予報を取得できませんでした。",left+p(10),right-p(10),240,265,font,c.quiet);return;}

    const int dayWidth=right-left-p(16);
    const auto dayLeft=[&](int day){return left+p(8)+dayWidth*day/dayCount;};
    const auto dayCenter=[&](int day){return (dayLeft(day)+dayLeft(day+1))/2;};
    const auto isToday=forecast.updated.substr(0,10)==forecast.days.front().date;
    std::optional<int> minTemperature,maxTemperature;
    for(int i=0;i<dayCount;++i){
        const auto& day=forecast.days[i];
        const int x=dayLeft(i),r=dayLeft(i+1);
        const auto weekday=isToday&&i==0?L"今日":isToday&&i==1?L"明日":weatherWeekday(day.date);
        label(weekday,x,r,228,245,smallFont,isToday&&i==0?c.accent:c.text,DT_CENTER);
        auto date=day.date.substr(5);
        date[2]=L'/';
        label(date,x,r,245,260,smallFont,c.quiet,DT_CENTER);
        condition(day.code,true,centeredIcon(dayCenter(i),260,21));
        label(weatherValue(day.high,L"°"),x,r,280,299,bold,warm,DT_CENTER);
        label(weatherValue(day.low,L"°"),x,r,322,341,bold,cool,DT_CENTER);
        label(weatherValue(day.rain,L"%"),x,r,340,354,smallFont,cool,DT_CENTER);
        for(const auto reading:{day.high,day.low})if(reading){
            minTemperature=std::min(minTemperature.value_or(*reading),*reading);
            maxTemperature=std::max(maxTemperature.value_or(*reading),*reading);
        }
    }
    if(minTemperature&&maxTemperature){
        const int span=std::max(6,*maxTemperature-*minTemperature+2);
        const double middle=(*maxTemperature+*minTemperature)/2.0;
        const auto chartY=[&](int value){return static_cast<float>((y(300)+y(322))/2.0-(value-middle)*(y(322)-y(300))/span);};
        const auto color=[](COLORREF value){return Gdiplus::Color(GetRValue(value),GetGValue(value),GetBValue(value));};
        Gdiplus::Graphics graph(dc);
        graph.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        const auto drawSeries=[&](std::optional<int> DailyWeather::*field,COLORREF tint,bool dashed){
            Gdiplus::Pen line(color(tint),static_cast<float>(p(2)));
            if(dashed)line.SetDashStyle(Gdiplus::DashStyleDash);
            Gdiplus::SolidBrush dot(color(tint)),outline(color(c.card));
            std::optional<Gdiplus::PointF> previous;
            const float radius=static_cast<float>(p(2));
            for(int i=0;i<dayCount;++i){
                const auto value=forecast.days[i].*field;
                if(!value){previous.reset();continue;}
                const Gdiplus::PointF point{static_cast<float>(dayCenter(i)),chartY(*value)};
                if(previous)graph.DrawLine(&line,*previous,point);
                graph.FillEllipse(&outline,point.X-radius-1,point.Y-radius-1,2*radius+2,2*radius+2);
                graph.FillEllipse(&dot,point.X-radius,point.Y-radius,2*radius,2*radius);
                previous=point;
            }
        };
        drawSeries(&DailyWeather::high,warm,false);
        drawSeries(&DailyWeather::low,cool,true);
    }
}
