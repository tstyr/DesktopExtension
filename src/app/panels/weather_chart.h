#pragma once
#include "app/panels/weather_art.h"
#include <gdiplus.h>
#include <optional>

namespace dx {
struct WeatherChartSample {
    int x{};
    std::optional<int> high,low;
    bool operator==(const WeatherChartSample&) const=default;
};

class WeatherChart {
    struct Series {
        Gdiplus::GraphicsPath curve;
        std::vector<Gdiplus::PointF> dots;
        void update(const std::array<WeatherChartSample,7>& samples,std::optional<int> WeatherChartSample::*field,
            double middle,int span,int top,int bottom) {
            curve.Reset();
            dots.clear();
            std::optional<Gdiplus::PointF> previous;
            for(const auto& sample:samples){
                const auto reading=sample.*field;
                if(!reading){curve.StartFigure();previous.reset();continue;}
                const Gdiplus::PointF point(static_cast<float>(sample.x),
                    static_cast<float>((top+bottom)/2.0-(*reading-middle)*(bottom-top)/span));
                if(previous){
                    // Both series use the same monotone easing in each interval. This keeps the
                    // curve between the two readings and preserves their high/low ordering.
                    const float step=(point.X-previous->X)/3.f;
                    curve.AddBezier(*previous,{previous->X+step,previous->Y},{point.X-step,point.Y},point);
                }
                previous=point;
                dots.push_back(point);
            }
        }

        void draw(Gdiplus::Graphics& graph,float stroke,COLORREF tint,COLORREF background,bool hollow) const {
            const auto color=weatherColor(tint);
            Gdiplus::Pen pen(color,stroke);
            pen.SetLineJoin(Gdiplus::LineJoinRound);
            pen.SetStartCap(Gdiplus::LineCapRound);pen.SetEndCap(Gdiplus::LineCapRound);
            if(curve.GetPointCount()>0)graph.DrawPath(&pen,&curve);
            const float radius=stroke*.77f;
            Gdiplus::SolidBrush inside(hollow?weatherColor(background):color);
            Gdiplus::Pen rim(color,std::max(1.f,stroke*.55f));
            for(const auto& point:dots){
                graph.FillEllipse(&inside,point.X-radius,point.Y-radius,2*radius,2*radius);
                graph.DrawEllipse(&rim,point.X-radius,point.Y-radius,2*radius,2*radius);
            }
        }
    };
    std::array<WeatherChartSample,7> samples_{};
    int top_{},bottom_{};
    Series high_,low_;

public:
    void draw(HDC dc,const std::array<WeatherChartSample,7>& samples,int top,int bottom,float stroke,
        COLORREF warm,COLORREF cool,COLORREF background,bool contrast) {
        if(samples!=samples_||top!=top_||bottom!=bottom_){
            samples_=samples;top_=top;bottom_=bottom;
            std::optional<int> min,max;
            for(const auto& sample:samples){
                for(auto value:{sample.high,sample.low})if(value){
                    min=std::min(min.value_or(*value),*value);
                    max=std::max(max.value_or(*value),*value);
                }
            }
            const int lo=min.value_or(0),hi=max.value_or(0);
            const int span=std::max(6,hi-lo+2);
            const double middle=(lo+hi)/2.0;
            high_.update(samples,&WeatherChartSample::high,middle,span,top,bottom);
            low_.update(samples,&WeatherChartSample::low,middle,span,top,bottom);
        }
        Gdiplus::Graphics graph(dc);
        graph.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        high_.draw(graph,stroke,warm,background,false);
        low_.draw(graph,stroke,cool,background,contrast);
    }
};
}
