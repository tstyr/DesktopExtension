#include "services/tray_apps.h"
#include "services/tray_icon_render.h"

namespace dx {
namespace {
using Pixel=std::uint32_t;

struct Channels {
    int r{},g{},b{},a{};
};
Channels channels(Pixel value){
    return {int((value>>16)&255),int((value>>8)&255),int(value&255),int(value>>24)};
}
Channels rgb(COLORREF value){return {GetRValue(value),GetGValue(value),GetBValue(value),255};}

Pixel packed(Channels c){
    return (Pixel(c.a)<<24)|(Pixel(c.r)<<16)|(Pixel(c.g)<<8)|Pixel(c.b);
}
int byte(double value){return std::clamp(static_cast<int>(std::lround(value)),0,255);}
int cover(int value,int background){
    const int delta=value-background;
    const int range=delta>0?255-background:background;
    return delta?(std::abs(delta)*255+range-1)/range:0;
}
bool neutral(Channels c){
    const int spread=std::max({c.r,c.g,c.b})-std::min({c.r,c.g,c.b});
    return c.a>=12&&spread<=std::max(2,(c.a*17)/100);
}
double luminance(Channels c){
    static const auto linear=[]{
        std::array<double,256> table{};
        for(size_t i=0;i<table.size();++i){
            const double s=static_cast<double>(i)/255;
            table[i]=s<=.04045?s/12.92:std::pow((s+.055)/1.055,2.4);
        }
        return table;
    }();
    return .2126*linear[c.r]+.7152*linear[c.g]+.0722*linear[c.b];
}
bool needsContrast(Channels c,double background){
    const auto straight=[&](int v){return std::min(255,(v*255+c.a/2)/c.a);};
    const double ink=luminance({straight(c.r),straight(c.g),straight(c.b),255});
    return (std::max(ink,background)+.05)/(std::min(ink,background)+.05)<3;
}
void colorExposedInk(std::vector<Pixel>& pixels,int w,int h,TrayIconColors colors){
    if(colors.foreground==CLR_INVALID||colors.backdrop==CLR_INVALID||
        std::ranges::none_of(pixels,[](auto pixel){return (pixel>>24)<12;}))return;
    const auto backdrop=luminance(rgb(colors.backdrop));
    const auto foreground=rgb(colors.foreground);
    std::vector<unsigned char> candidates(pixels.size());
    std::vector<size_t> connected;
    connected.reserve(pixels.size());
    const auto visitNeighbors=[&](size_t index,const auto& visit){
        const int x=static_cast<int>(index%w),y=static_cast<int>(index/w);
        if(x>0)visit(index-1);
        if(x+1<w)visit(index+1);
        if(y>0)visit(index-w);
        if(y+1<h)visit(index+w);
    };
    for(size_t i=0;i<pixels.size();++i){
        const auto c=channels(pixels[i]);
        if(neutral(c)&&needsContrast(c,backdrop))candidates[i]=1;
    }
    for(size_t i=0;i<pixels.size();++i){
        if(!candidates[i])continue;
        const int x=static_cast<int>(i%w),y=static_cast<int>(i/w);
        bool exposed=x==0||x==w-1||y==0||y==h-1;
        visitNeighbors(i,[&](size_t next){exposed|=(pixels[next]>>24)<12;});
        if(exposed){candidates[i]=0;connected.push_back(i);}
    }
    // Only neutral strokes connected to the outside are themed. Interior marks in colored icons keep their ink.
    for(size_t at=0;at<connected.size();++at){
        const auto i=connected[at];
        const int a=static_cast<int>(pixels[i]>>24);
        const auto scale=[&](int channel){return (channel*a+127)/255;};
        pixels[i]=packed({scale(foreground.r),scale(foreground.g),scale(foreground.b),a});
        visitNeighbors(i,[&](size_t next){if(candidates[next]){candidates[next]=0;connected.push_back(next);}});
    }
}

struct Sample {
    int lo{},hi{};
    double fraction{};
};
Sample sampleAt(int at,int source,int target){
    const double centered=std::clamp((at+.5)*source/target-.5,0.,static_cast<double>(source-1));
    const int low=static_cast<int>(centered);
    return {low,std::min(low+1,source-1),centered-low};
}
Channels interpolate(std::span<const Pixel> pixels,int stride,Sample x,Sample y){
    const auto p00=channels(pixels[y.lo*stride+x.lo]);
    const auto p10=channels(pixels[y.lo*stride+x.hi]);
    const auto p01=channels(pixels[y.hi*stride+x.lo]);
    const auto p11=channels(pixels[y.hi*stride+x.hi]);
    const auto mix=[&](int Channels::*member){
        const auto top=std::lerp(p00.*member,p10.*member,x.fraction);
        const auto bottom=std::lerp(p01.*member,p11.*member,x.fraction);
        return byte(std::lerp(top,bottom,y.fraction));
    };
    return {mix(&Channels::r),mix(&Channels::g),mix(&Channels::b),mix(&Channels::a)};
}
Channels blendEdge(Channels c,Channels backdrop){
    // A color-keyed HWND drops only exact key pixels. Blend exposed edges against the bar material,
    // so the key color never becomes visible around the icon.
    if(c.a<5)return {};
    const auto rest=[&](int channel){return (channel*(255-c.a)+127)/255;};
    return {std::min(255,c.r+rest(backdrop.r)),std::min(255,c.g+rest(backdrop.g)),
        std::min(255,c.b+rest(backdrop.b)),255};
}
}

void recoverTrayAlpha(std::span<Pixel> pixels,Pixel background){
    const auto bg=channels(background);
    for(auto& pixel:pixels){
        const auto c=channels(pixel);
        if(std::max({std::abs(c.r-bg.r),std::abs(c.g-bg.g),std::abs(c.b-bg.b)})<=7){
            pixel=0;
            continue;
        }
        const int a=std::max({cover(c.r,bg.r),cover(c.g,bg.g),cover(c.b,bg.b)});
        const auto unmix=[&](int v,int b){return std::clamp(v-(b*(255-a)+127)/255,0,a);};
        pixel=packed({unmix(c.r,bg.r),unmix(c.g,bg.g),unmix(c.b,bg.b),a});
    }
}

TrayIcon::TrayIcon(int width,int height,std::vector<Pixel> pixels):
    width_(width),height_(height),pixels_(std::move(pixels)){}
TrayIcon::~TrayIcon(){if(bitmap_)DeleteObject(bitmap_);}
bool TrayIcon::valid() const{
    return width_>0&&height_>0&&pixels_.size()==static_cast<size_t>(width_)*height_;
}
bool TrayIcon::sameImage(const TrayIcon& other) const{
    return width_==other.width_&&height_==other.height_&&pixels_==other.pixels_;
}
bool TrayIcon::prepare(int w,int h,TrayIconColors colors) const{
    if(bitmap_&&w==drawWidth_&&h==drawHeight_&&colors==drawColors_)return true;

    auto original=pixels_;
    colorExposedInk(original,width_,height_,colors);
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=w;
    info.bmiHeader.biHeight=-h;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    void* bits{};
    const auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bitmap||!bits){if(bitmap)DeleteObject(bitmap);return false;}
    auto* dest=static_cast<Pixel*>(bits);
    const auto backdrop=rgb(colors.backdrop);
    for(int y=0;y<h;++y){
        const auto row=sampleAt(y,height_,h);
        for(int x=0;x<w;++x){
            const auto c=interpolate(original,width_,sampleAt(x,width_,w),row);
            dest[y*w+x]=packed(colors.keyedSurface?blendEdge(c,backdrop):c);
        }
    }
    if(bitmap_)DeleteObject(bitmap_);
    bitmap_=bitmap;
    drawWidth_=w;
    drawHeight_=h;
    drawColors_=colors;
    return true;
}
void TrayIcon::draw(HDC target,RECT bounds,TrayIconColors colors) const{
    const int boxWidth=width(bounds),boxHeight=height(bounds);
    if(!valid()||boxWidth<=0||boxHeight<=0||boxWidth>256||boxHeight>256)return;
    int w=std::max(1,std::min(boxWidth,MulDiv(boxHeight,width_,height_)));
    int h=std::max(1,std::min(boxHeight,MulDiv(boxWidth,height_,width_)));
    // Standard DPI usually leaves a few spare pixels. Keep the original grid for such small enlargements.
    if(w>=width_&&h>=height_&&w*5<=width_*6&&h*5<=height_*6){w=width_;h=height_;}
    if(!prepare(w,h,colors))return;
    const auto source=CreateCompatibleDC(target);
    if(!source)return;
    if(const auto previous=SelectObject(source,bitmap_);previous&&previous!=HGDI_ERROR){
        AlphaBlend(target,bounds.left+(boxWidth-w)/2,bounds.top+(boxHeight-h)/2,w,h,
            source,0,0,w,h,BLENDFUNCTION{AC_SRC_OVER,0,255,AC_SRC_ALPHA});
        SelectObject(source,previous);
    }
    DeleteDC(source);
}
}
