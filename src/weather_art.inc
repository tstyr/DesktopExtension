namespace {
enum class WeatherIcon { clear, partlyCloudy, cloudy, rain, snow, storm, fog, moon, nightCloudy, nightOvercast };

std::optional<WeatherIcon> weatherIcon(std::optional<int> code,std::optional<bool> daylight) {
    const auto condition=weatherCondition(code);
    if(!condition)return {};
    switch(*condition){
    case WeatherCondition::clear:return daylight==false?WeatherIcon::moon:WeatherIcon::clear;
    case WeatherCondition::partlyCloudy:return daylight==false?WeatherIcon::nightCloudy:WeatherIcon::partlyCloudy;
    case WeatherCondition::cloudy:return daylight==false?WeatherIcon::nightOvercast:WeatherIcon::cloudy;
    case WeatherCondition::fog:return WeatherIcon::fog;
    case WeatherCondition::rain:return WeatherIcon::rain;
    case WeatherCondition::snow:return WeatherIcon::snow;
    case WeatherCondition::storm:return WeatherIcon::storm;
    }
    return {};
}

Gdiplus::Color weatherColor(COLORREF rgb) {
    return {GetRValue(rgb),GetGValue(rgb),GetBValue(rgb)};
}

struct WeatherArt {
    Gdiplus::GraphicsPath sun,cloud,moon,rain,snow,bolt,mist;
    WeatherArt() {
        sun.AddEllipse(7.f,7.f,10.f,10.f);
        for(int i=0;i<8;++i){
            const float angle=i*.78539816f;
            sun.AddEllipse(11.f+std::cos(angle)*9.f,11.f+std::sin(angle)*9.f,2.f,2.f);
        }
        cloud.AddBezier(6.f,17.f,1.f,17.f,1.f,10.f,6.f,10.f);
        cloud.AddBezier(6.f,10.f,7.f,4.f,16.f,3.f,18.f,10.f);
        cloud.AddBezier(18.f,10.f,23.f,10.f,23.f,17.f,18.f,17.f);
        cloud.CloseFigure();
        moon.AddBezier(14.f,3.f,-1.f,2.f,0.f,23.f,14.f,21.f);
        moon.AddBezier(14.f,21.f,18.f,21.f,21.f,18.f,22.f,15.f);
        moon.AddBezier(22.f,15.f,14.f,18.f,8.f,10.f,14.f,3.f);
        moon.CloseFigure();
        for(float x:{6.f,12.f,18.f}){
            rain.StartFigure();
            rain.AddBezier(x,18.f,x-.6f,19.f,x-2.4f,20.3f,x-2.4f,21.3f);
            rain.AddBezier(x-2.4f,21.3f,x-2.4f,23.6f,x+1.6f,23.6f,x+1.6f,21.3f);
            rain.AddBezier(x+1.6f,21.3f,x+1.6f,20.3f,x+.4f,19.f,x,18.f);
            rain.CloseFigure();
            snow.AddEllipse(x-1.5f,19.f+(x==12.f?1.5f:0.f),3.f,3.f);
        }
        const Gdiplus::PointF lightning[]{{11,13},{16,13},{13,17},{17,17},{8,24},{10,19},{7,19}};
        bolt.AddPolygon(lightning,static_cast<INT>(std::size(lightning)));
        mist.AddLine(4.f,19.f,20.f,19.f);
        mist.StartFigure();
        mist.AddLine(8.f,22.f,16.f,22.f);
    }

    void draw(HDC dc,RECT area,std::optional<WeatherIcon> icon,const ui::Theme& theme,bool light,bool contrast) const {
        if(!icon||width(area)<3)return;
        const auto gold=light?RGB(219,126,37):RGB(255,186,95);
        const auto silver=light?RGB(111,133,155):RGB(181,202,221);
        const auto slate=light?RGB(86,108,134):RGB(139,163,190);
        const auto blue=light?RGB(39,114,184):RGB(108,183,255);
        const auto ice=light?RGB(70,126,154):RGB(208,239,253);
        Gdiplus::Graphics graphics(dc);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        const float unit=width(area)/24.f;
        graphics.TranslateTransform(static_cast<float>(area.left),static_cast<float>(area.top));
        graphics.ScaleTransform(unit,unit);
        const auto fill=[&](const Gdiplus::GraphicsPath& path,COLORREF tint,float x=0,float y=0,float scale=1){
            const auto saved=graphics.Save();
            graphics.TranslateTransform(x,y);
            graphics.ScaleTransform(scale,scale);
            Gdiplus::SolidBrush brush(weatherColor(contrast?theme.text:tint));
            graphics.FillPath(&brush,&path);
            graphics.Restore(saved);
        };
        switch(*icon){
        case WeatherIcon::clear:fill(sun,gold);break;
        case WeatherIcon::moon:fill(moon,gold);break;
        case WeatherIcon::cloudy:fill(cloud,silver,0,1);break;
        case WeatherIcon::nightOvercast:fill(cloud,slate,0,1);break;
        case WeatherIcon::partlyCloudy:
        case WeatherIcon::nightCloudy:{
            const bool night=*icon==WeatherIcon::nightCloudy;
            fill(night?moon:sun,gold,0,0,.68f);
            // A surface-colored gap keeps both silhouettes legible in high contrast.
            if(contrast){
                const auto saved=graphics.Save();
                graphics.TranslateTransform(2.5f,5.f);graphics.ScaleTransform(.90f,.90f);
                Gdiplus::Pen gap(weatherColor(theme.base),1.6f);
                graphics.DrawPath(&gap,&cloud);
                graphics.Restore(saved);
            }
            fill(cloud,night?slate:silver,2.5f,5.f,.90f);
            break;
        }
        case WeatherIcon::rain:fill(cloud,slate,0,-1);fill(rain,blue);break;
        case WeatherIcon::snow:fill(cloud,silver,0,-1);fill(snow,ice);break;
        case WeatherIcon::storm:fill(cloud,slate,0,-1);fill(bolt,light?RGB(183,131,17):RGB(255,221,94));break;
        case WeatherIcon::fog:{
            fill(cloud,silver,0,-1);
            Gdiplus::Pen strokes(weatherColor(contrast?theme.text:slate),1.45f);
            strokes.SetStartCap(Gdiplus::LineCapRound);strokes.SetEndCap(Gdiplus::LineCapRound);
            graphics.DrawPath(&strokes,&mist);
            break;
        }
        }
    }
};
}
