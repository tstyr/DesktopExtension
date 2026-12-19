#pragma once
#include "core/common.h"
#include <memory>

namespace dx {
inline constexpr UINT WM_THUMBNAILS=WM_APP+26;
class Thumbnails {
public:
    struct State;
    explicit Thumbnails(HWND owner);
    ~Thumbnails();
    void request(const std::wstring& file);
    bool draw(HDC dc,RECT area,const std::wstring& file);
    COLORREF tint(const std::wstring& file);
private:
    std::shared_ptr<State> state_;
};
}
