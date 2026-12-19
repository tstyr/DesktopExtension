#include "graphics/thumbnails.h"
#include <shobjidl.h>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <winrt/base.h>

namespace dx {
struct Thumbnails::State {
    ~State(){for(auto& [path,bitmap]:cache)if(bitmap)DeleteObject(bitmap);}
    std::mutex mutex;
    HWND owner{};
    std::deque<std::wstring> pending,order;
    std::unordered_set<std::wstring> requested;
    std::unordered_map<std::wstring,HBITMAP> cache;
    bool running{};
};
Thumbnails::Thumbnails(HWND owner):state_(std::make_shared<State>()){state_->owner=owner;}
Thumbnails::~Thumbnails(){std::lock_guard lock(state_->mutex);state_->owner=nullptr;}
void Thumbnails::request(const std::wstring& path){
    if(path.empty())return;
    {
        std::lock_guard lock(state_->mutex);
        if(state_->cache.contains(path)||state_->requested.contains(path)||state_->pending.size()>=40)return;
        state_->pending.push_back(path);state_->requested.insert(path);
        if(state_->running)return;
        state_->running=true;
    }
    std::thread([state=state_]{
        try{
            winrt::init_apartment();
            for(;;){
                std::wstring file;
                {
                    std::lock_guard lock(state->mutex);
                    if(!state->owner||state->pending.empty()){state->running=false;break;}
                    file=std::move(state->pending.front());state->pending.pop_front();
                }
                ComPtr<IShellItemImageFactory> factory;
                HBITMAP bitmap{};
                if(SUCCEEDED(SHCreateItemFromParsingName(file.c_str(),nullptr,IID_PPV_ARGS(&factory))))
                    factory->GetImage({160,94},SIIGBF_THUMBNAILONLY|SIIGBF_BIGGERSIZEOK,&bitmap);
                std::lock_guard lock(state->mutex);
                state->requested.erase(file);
                while(state->order.size()>=48){
                    const auto found=state->cache.find(state->order.front());
                    if(found!=state->cache.end()){
                        if(found->second)DeleteObject(found->second);
                        state->cache.erase(found);
                    }
                    state->order.pop_front();
                }
                state->cache.emplace(file,bitmap);state->order.push_back(std::move(file));
                if(state->owner)PostMessageW(state->owner,WM_THUMBNAILS,0,0);
            }
            winrt::uninit_apartment();
        }catch(...){
            std::lock_guard lock(state->mutex);state->pending.clear();state->requested.clear();state->running=false;
        }
    }).detach();
}
bool Thumbnails::draw(HDC dc,RECT area,const std::wstring& path){
    std::lock_guard lock(state_->mutex);
    const auto found=state_->cache.find(path);
    if(found==state_->cache.end()||!found->second)return false;
    BITMAP data{};
    if(!GetObjectW(found->second,sizeof(data),&data)||!data.bmWidth||!data.bmHeight)return false;
    auto source=CreateCompatibleDC(dc);
    auto old=SelectObject(source,found->second);
    const double targetAspect=static_cast<double>(width(area))/std::max(1,height(area));
    const double sourceAspect=static_cast<double>(data.bmWidth)/data.bmHeight;
    const int drawW=sourceAspect>targetAspect?static_cast<int>(data.bmHeight*targetAspect):data.bmWidth;
    const int drawH=sourceAspect<targetAspect?static_cast<int>(data.bmWidth/targetAspect):data.bmHeight;
    const auto mode=SetStretchBltMode(dc,HALFTONE);
    const bool ok=StretchBlt(dc,area.left,area.top,width(area),height(area),source,
        (data.bmWidth-drawW)/2,(data.bmHeight-drawH)/2,drawW,drawH,SRCCOPY)!=0;
    SetStretchBltMode(dc,mode);SelectObject(source,old);DeleteDC(source);
    return ok;
}
COLORREF Thumbnails::tint(const std::wstring& path) {
    if (path.empty()) return CLR_INVALID;
    constexpr int side = 15;
    auto dc = CreateCompatibleDC(nullptr);
    if (!dc) return CLR_INVALID;
    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=side;info.bmiHeader.biHeight=-side;info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    void* bits{};
    const auto bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!bitmap||!bits){if(bitmap)DeleteObject(bitmap);DeleteDC(dc);return CLR_INVALID;}
    auto selected=SelectObject(dc,bitmap);
    COLORREF color=CLR_INVALID;
    if(draw(dc,{0,0,side,side},path)){
        GdiFlush();
        const auto pixels=static_cast<const DWORD*>(bits);
        unsigned r=0,g=0,b=0,weight=0;
        for(int i=0;i<side*side;++i){
            const auto red=(pixels[i]>>16)&255,green=(pixels[i]>>8)&255,blue=pixels[i]&255;
            const auto saturation=std::max({red,green,blue})-std::min({red,green,blue});
            const auto vote=5+saturation/12;
            r+=red*vote;g+=green*vote;b+=blue*vote;weight+=vote;
        }
        if(weight)color=RGB(r/weight,g/weight,b/weight);
    }
    SelectObject(dc,selected);DeleteObject(bitmap);DeleteDC(dc);
    if(color==CLR_INVALID)request(path);
    return color;
}
}
