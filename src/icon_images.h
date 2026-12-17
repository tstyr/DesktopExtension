#pragma once
#include "common.h"
#include <gdiplus.h>
#include <wincodec.h>
#include <unordered_map>

namespace dx {
class DockImages {
    struct Image {
        std::unique_ptr<Gdiplus::Bitmap> pixels;
        RECT visible{};
        unsigned long long used{};
    };
    ComPtr<IWICImagingFactory> factory_;
    std::unordered_map<std::wstring,Image> images_;
    unsigned long long use_{};
    Image decode(HICON icon);
    Image load(const std::wstring& target);
public:
    bool draw(HDC dc,RECT area,const std::wstring& target);
    void clear(){images_.clear();factory_.Reset();}
};
}
