#pragma once
#include "core/common.h"
#include "graphics/design.h"
#include "services/weather.h"
#include <gdiplus.h>
#include <optional>

namespace dx {
enum class WeatherIcon { clear, partlyCloudy, cloudy, rain, snow, storm, fog, moon, nightCloudy, nightOvercast, count };

inline std::optional<WeatherIcon> weatherIcon(std::optional<int> code,std::optional<bool> daylight) {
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

inline Gdiplus::Color weatherColor(COLORREF rgb) {
    return {GetRValue(rgb),GetGValue(rgb),GetBValue(rgb)};
}

struct WeatherArt {
    static constexpr float iconSize=24.f;
    static constexpr float precipitationCloudY=-1.f;
    static constexpr float skyScale=.68f,overlapX=2.5f,overlapY=5.f,overlapScale=.90f;
    static constexpr float mistWidth=1.45f;
    Gdiplus::GraphicsPath sun,cloud,moon,rain,snow,bolt,mist;
    std::array<Gdiplus::PointF,static_cast<size_t>(WeatherIcon::count)> centers{};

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
            rain.AddBezier(x,18.f,x-.5f,19.f,x-2.f,20.3f,x-2.f,21.3f);
            rain.AddBezier(x-2.f,21.3f,x-2.f,23.6f,x+2.f,23.6f,x+2.f,21.3f);
            rain.AddBezier(x+2.f,21.3f,x+2.f,20.3f,x+.5f,19.f,x,18.f);
            rain.CloseFigure();
            snow.AddEllipse(x-1.5f,19.f+(x==12.f?1.5f:0.f),3.f,3.f);
        }
        const Gdiplus::PointF lightning[]{{11,13},{16,13},{13,17},{17,17},{8,24},{10,19},{7,19}};
        bolt.AddPolygon(lightning,static_cast<INT>(std::size(lightning)));
        mist.AddLine(4.f,19.f,20.f,19.f);
        mist.StartFigure();
        mist.AddLine(8.f,22.f,16.f,22.f);

        // Flatten the curves so the bounds follow the visible silhouette.
        const auto bounds=[](const Gdiplus::GraphicsPath& path,float x=0,float y=0,float scale=1){
            Gdiplus::GraphicsPath outline;
            outline.AddPath(&path,FALSE);
            outline.Flatten(nullptr,.05f);
            Gdiplus::RectF rect;
            outline.GetBounds(&rect);
            return Gdiplus::RectF{x+rect.X*scale,y+rect.Y*scale,rect.Width*scale,rect.Height*scale};
        };
        const auto setCenter=[&](WeatherIcon icon,Gdiplus::RectF rect){
            centers[static_cast<size_t>(icon)]={rect.X+rect.Width/2,rect.Y+rect.Height/2};
        };
        const auto setCombinedCenter=[&](WeatherIcon icon,const Gdiplus::RectF& first,const Gdiplus::RectF& second){
            Gdiplus::RectF combined;
            Gdiplus::RectF::Union(combined,first,second);
            setCenter(icon,combined);
        };
        setCenter(WeatherIcon::clear,bounds(sun));
        setCenter(WeatherIcon::moon,bounds(moon));
        const auto cloudOnly=bounds(cloud);
        setCenter(WeatherIcon::cloudy,cloudOnly);
        setCenter(WeatherIcon::nightOvercast,cloudOnly);
        const auto overlap=bounds(cloud,overlapX,overlapY,overlapScale);
        setCombinedCenter(WeatherIcon::partlyCloudy,bounds(sun,0,0,skyScale),overlap);
        setCombinedCenter(WeatherIcon::nightCloudy,bounds(moon,0,0,skyScale),overlap);
        const auto precipitationCloud=bounds(cloud,0,precipitationCloudY);
        setCombinedCenter(WeatherIcon::rain,precipitationCloud,bounds(rain));
        setCombinedCenter(WeatherIcon::snow,precipitationCloud,bounds(snow));
        setCombinedCenter(WeatherIcon::storm,precipitationCloud,bounds(bolt));
        auto mistBounds=bounds(mist);
        mistBounds.Inflate(mistWidth/2,mistWidth/2);
        setCombinedCenter(WeatherIcon::fog,precipitationCloud,mistBounds);
    }

    void draw(HDC dc,RECT area,std::optional<WeatherIcon> icon,const ui::Theme& theme,bool light,bool contrast) const {
        const int size=std::min(width(area),height(area));
        if(!icon||size<3)return;
        const auto gold=light?RGB(219,126,37):RGB(255,186,95);
        const auto silver=light?RGB(111,133,155):RGB(181,202,221);
        const auto slate=light?RGB(86,108,134):RGB(139,163,190);
        const auto blue=light?RGB(39,114,184):RGB(108,183,255);
        const auto ice=light?RGB(70,126,154):RGB(208,239,253);
        Gdiplus::Graphics graphics(dc);
        graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        const float unit=size/iconSize;
        const auto center=centers[static_cast<size_t>(*icon)];
        graphics.TranslateTransform(area.left+width(area)/2.f-center.X*unit,
            area.top+height(area)/2.f-center.Y*unit);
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
        case WeatherIcon::cloudy:fill(cloud,silver);break;
        case WeatherIcon::nightOvercast:fill(cloud,slate);break;
        case WeatherIcon::partlyCloudy:
        case WeatherIcon::nightCloudy:{
            const bool night=*icon==WeatherIcon::nightCloudy;
            fill(night?moon:sun,gold,0,0,skyScale);
            // A surface-colored gap keeps both silhouettes legible in high contrast.
            if(contrast){
                const auto saved=graphics.Save();
                graphics.TranslateTransform(overlapX,overlapY);graphics.ScaleTransform(overlapScale,overlapScale);
                Gdiplus::Pen gap(weatherColor(theme.base),1.6f);
                graphics.DrawPath(&gap,&cloud);
                graphics.Restore(saved);
            }
            fill(cloud,night?slate:silver,overlapX,overlapY,overlapScale);
            break;
        }
        case WeatherIcon::rain:fill(cloud,slate,0,precipitationCloudY);fill(rain,blue);break;
        case WeatherIcon::snow:fill(cloud,silver,0,precipitationCloudY);fill(snow,ice);break;
        case WeatherIcon::storm:fill(cloud,slate,0,precipitationCloudY);fill(bolt,light?RGB(183,131,17):RGB(255,221,94));break;
        case WeatherIcon::fog:{
            fill(cloud,silver,0,precipitationCloudY);
            Gdiplus::Pen strokes(weatherColor(contrast?theme.text:slate),mistWidth);
            strokes.SetStartCap(Gdiplus::LineCapRound);strokes.SetEndCap(Gdiplus::LineCapRound);
            graphics.DrawPath(&strokes,&mist);
            break;
        }
        case WeatherIcon::count:break;
        }
    }
};
}
