#include "graphics/glass.h"
#include "graphics/control_input.h"
#include <commctrl.h>
#include <cstring>
#include <windowsx.h>

namespace dx::ui {
namespace {
constexpr wchar_t layerClass[] = L"DesktopExtension.Material";
constexpr wchar_t inputClass[] = L"DesktopExtension.MaterialInput";
constexpr wchar_t pressedButton[] = L"DesktopExtension.PressedButton";
constexpr wchar_t lastPressed[] = L"DesktopExtension.LastPressed";
constexpr wchar_t hoveredControl[] = L"DesktopExtension.HoveredControl";
constexpr int inputModeOffset = 0;
LRESULT CALLBACK frameProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(hwnd, msg, w, l);
}
LRESULT CALLBACK inputProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    const auto content = reinterpret_cast<HWND>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    const bool aboveContent = GetWindowLongPtrW(hwnd, inputModeOffset) == static_cast<LONG_PTR>(SurfaceInput::aboveContent);
    const auto controlUnderPointer = [&] {
        POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ClientToScreen(hwnd, &point);
        return childAt(content, point);
    };
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_MOUSEMOVE && content) {
        if (!aboveContent) {
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tracking);
            PostMessageW(content, WM_SURFACE_HOVER, reinterpret_cast<WPARAM>(controlUnderPointer()), 0);
        }else{
            const auto child=controlUnderPointer();
            const auto target=GetPropW(child,surfaceHoverControl)?child:nullptr;
            if(target!=GetPropW(hwnd,hoveredControl)){
                if(target){
                    SetPropW(hwnd,hoveredControl,target);
                    TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,hwnd,0};
                    TrackMouseEvent(&tracking);
                }else RemovePropW(hwnd,hoveredControl);
                PostMessageW(content,WM_SURFACE_HOVER,reinterpret_cast<WPARAM>(target),0);
            }
        }
        return 0;
    }
    if (msg == WM_MOUSELEAVE && content) {
        if(!aboveContent||RemovePropW(hwnd,hoveredControl))PostMessageW(content,WM_SURFACE_HOVER,0,0);
        return 0;
    }
    if ((msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) && content) {
        const auto target = controlUnderPointer();
        // A second quick press on the same control, as that control itself would count it.
        const bool repeated = msg == WM_LBUTTONDBLCLK && GetPropW(hwnd, lastPressed) == target;
        SetPropW(hwnd, lastPressed, target);
        wchar_t type[32]{};
        GetClassNameW(target, type, static_cast<int>(std::size(type)));
        const std::wstring_view controlType(type);
        if (controlType == TRACKBAR_CLASSW || controlType == WC_LISTBOXW) {
            // Color-keyed pixels route the press through this backing window.
            POINT point{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            MapWindowPoints(hwnd, target, &point, 1);
            SendMessageW(target, WM_LBUTTONDOWN, w, MAKELPARAM(point.x, point.y));
        } else if (controlType == L"Button") {
            // A button reports the second press of a double-click when it goes down and sends
            // nothing on its release. A bar click has always counted each release.
            if (repeated && !aboveContent)
                PostMessageW(content, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(target), BN_DOUBLECLICKED), reinterpret_cast<LPARAM>(target));
            else if (SetPropW(hwnd, pressedButton, target)) SetCapture(hwnd);
        }
        return 0;
    }
    if (msg == WM_LBUTTONUP && content) {
        const auto pressed = reinterpret_cast<HWND>(RemovePropW(hwnd, pressedButton));
        if (GetCapture() == hwnd) ReleaseCapture();
        if (pressed && pressed == controlUnderPointer()) {
            const auto command = MAKEWPARAM(GetDlgCtrlID(pressed), BN_CLICKED);
            // A live item can be replaced as soon as input capture ends.
            if (GetPropW(pressed, immediateSurfaceClick))
                SendMessageW(content, WM_COMMAND, command, reinterpret_cast<LPARAM>(pressed));
            else
                PostMessageW(content, WM_COMMAND, command, reinterpret_cast<LPARAM>(pressed));
        }
        return 0;
    }
    if (msg == WM_MOUSEWHEEL && content && !aboveContent) {
        // The same applies to the wheel over a list row. Its position is in screen pixels.
        const auto target = childAt(content, {GET_X_LPARAM(l), GET_Y_LPARAM(l)});
        wchar_t type[32]{};
        GetClassNameW(target, type, static_cast<int>(std::size(type)));
        if (std::wstring_view(type) == WC_LISTBOXW) SendMessageW(target, msg, w, l);
        return 0;
    }
    if (msg == WM_CAPTURECHANGED || msg == WM_NCDESTROY) RemovePropW(hwnd, pressedButton);
    if(msg==WM_NCDESTROY){RemovePropW(hwnd,lastPressed);RemovePropW(hwnd,hoveredControl);}
    if (msg == WM_CONTEXTMENU) {
        // As with a real control, the content learns which child was clicked. The position is in screen pixels.
        if (content) {
            const auto target = childAt(content, {GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            PostMessageW(content, msg, reinterpret_cast<WPARAM>(target ? target : content), l);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}
float saturate(float value) { return std::clamp(value, 0.0f, 1.0f); }
struct LinearColor {
    float r{}, g{}, b{};
};
LinearColor fromColor(COLORREF c) {
    return {static_cast<float>(GetRValue(c)), static_cast<float>(GetGValue(c)), static_cast<float>(GetBValue(c))};
}
LinearColor blend(LinearColor a, LinearColor b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t};
}
DWORD premultiplied(LinearColor color, float coverage, float alpha, float shadow) {
    const auto realAlpha = saturate(coverage * alpha);
    const auto underlay = saturate(shadow) * (1.0f - realAlpha);
    const auto channel = [&](float v) { return static_cast<DWORD>(std::clamp(v * realAlpha + 8.0f * underlay, 0.f, 255.f) + .5f); };
    const auto outputAlpha = static_cast<DWORD>(saturate(realAlpha + underlay) * 255.0f + .5f);
    return (outputAlpha << 24) | (channel(color.r) << 16) | (channel(color.g) << 8) | channel(color.b);
}
}
float SurfaceShape::distance(float x, float y) const {
    const auto halfW = width * .5f, halfH = height * .5f;
    const auto r = std::clamp(static_cast<float>(radius), 0.0f, std::min(halfW, halfH));
    const auto a = std::abs(x - halfW) - (halfW - r);
    const auto b = std::abs(y - halfH) - (halfH - r);
    if (a <= 0 || b <= 0) return std::max(a, b) - r;
    return std::sqrt(a * a + b * b) - r;
}
bool SurfaceShape::contains(int x, int y) const {
    return x >= 0 && y >= 0 && x < width && y < height && distance(x + .5f, y + .5f) <= 0;
}
HRGN SurfaceShape::region() const {
    if (width <= 0 || height <= 0 || height > 16384) return nullptr;
    const auto corner = std::clamp(radius, 0, std::min(width, height) / 2);
    std::vector<RECT> rows;
    rows.reserve(static_cast<size_t>(corner * 2 + 1));
    for (int y = 0; y < height; ++y) {
        int left = 0, right = width;
        if (y < corner || y >= height - corner) {
            int low = 0, high = corner;
            while (low < high) {
                const int at = (low + high) / 2;
                if (contains(at, y)) high = at; else low = at + 1;
            }
            left = low;
            right = width - left;
        }
        if (!rows.empty() && rows.back().left == left && rows.back().right == right) ++rows.back().bottom;
        else rows.push_back({left, y, right, y + 1});
    }
    const auto bytes = static_cast<DWORD>(rows.size() * sizeof(RECT));
    std::vector<DWORD> data((sizeof(RGNDATAHEADER) + bytes + sizeof(DWORD) - 1) / sizeof(DWORD));
    auto* region = reinterpret_cast<RGNDATA*>(data.data());
    region->rdh = {sizeof(RGNDATAHEADER), RDH_RECTANGLES, static_cast<DWORD>(rows.size()), bytes, {0, 0, width, height}};
    std::memcpy(region->Buffer, rows.data(), bytes);
    return ExtCreateRegion(nullptr, static_cast<DWORD>(sizeof(RGNDATAHEADER)) + bytes, region);
}
void clipSurface(HWND window, int w, int h, int radius, bool redraw) {
    if (auto region = SurfaceShape{w, h, radius}.region()) {
        if (!SetWindowRgn(window, region, redraw)) DeleteObject(region);
    }
}
GlassSurface::~GlassSurface() { reset(); }
bool GlassSurface::create() {
    if (window_) return true;
    WNDCLASSW windowClass{};
    windowClass.hInstance = instance(); windowClass.lpszClassName = layerClass; windowClass.lpfnWndProc = frameProc;
    if (!RegisterClassW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        layerClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance(), nullptr);
    return window_ != nullptr;
}
void GlassSurface::releaseBitmap() {
    if (dc_ && previous_) SelectObject(dc_, previous_);
    if (bitmap_) DeleteObject(bitmap_);
    if (dc_) DeleteDC(dc_);
    dc_ = nullptr; bitmap_ = nullptr; previous_ = nullptr; pixels_ = nullptr;
    width_ = height_ = stride_ = capacityHeight_ = 0;
}
bool GlassSurface::allocate(int width, int height) {
    if (width <= 0 || height <= 0 || static_cast<unsigned long long>(width) * height > 8'000'000) return false;
    if (pixels_ && width <= stride_ && height <= capacityHeight_) {
        width_ = width;
        height_ = height;
        return true;
    }
    const int reserveWidth=std::max(stride_,(width+63)/64*64);
    const int reserveHeight=std::max(capacityHeight_,(height+63)/64*64);
    releaseBitmap();
    const bool reserve=static_cast<unsigned long long>(reserveWidth)*reserveHeight<=8'000'000;
    stride_=reserve?reserveWidth:width;
    capacityHeight_=reserve?reserveHeight:height;
    dc_ = CreateCompatibleDC(nullptr);
    if (!dc_) return false;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = stride_; info.bmiHeader.biHeight = -capacityHeight_;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32; info.bmiHeader.biCompression = BI_RGB;
    bitmap_ = CreateDIBSection(dc_, &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&pixels_), nullptr, 0);
    if (!bitmap_ || !pixels_) { releaseBitmap(); return false; }
    previous_ = SelectObject(dc_, bitmap_);
    if (!previous_ || previous_ == HGDI_ERROR) { previous_ = nullptr; releaseBitmap(); return false; }
    width_ = width; height_ = height;
    return true;
}
void GlassSurface::rasterize(const SurfaceShape& s, int fringe, const Material& m) {
    const auto tone = fromColor(m.tone), shade = fromColor(m.shade), rim = fromColor(m.rim), tint = fromColor(m.tint);
    const float compactAlpha = std::clamp(m.opacity / 100.f * (m.frost ? .978f : .88f), .66f, .986f);
    const float dense = .981f + m.opacity * .00016f;
    const float body = m.opaque ? 1.0f : std::lerp(compactAlpha,dense,m.density);
    const float shadowFalloff = static_cast<float>(std::max(1, fringe));
    for (int y = 0; y < height_; ++y) {
        const auto fy = y + .5f - fringe;
        const float v = saturate(fy / std::max(1, s.height));
        const auto base = blend(tone, shade, saturate(v * 1.4f));
        const float upper = (1 - v) * (1 - v);
        const float reflected = (m.frost ? .020f : .054f) * upper;
        const auto interior = blend(base, tint, reflected);
        const float ry = m.light ? .12f : .27f;
        auto* row = pixels_ + static_cast<size_t>(y) * stride_;
        const auto sample = [&](int x) {
            const auto fx = x + .5f - fringe;
            const auto dist = s.distance(fx, fy);
            const auto cover = saturate(.58f - dist);
            const auto shadowDist = s.distance(fx, fy - fringe * .24f);
            const auto fall = saturate(1 - std::max(0.0f, shadowDist) / shadowFalloff);
            const auto shadow = fall * fall * fall * ry;
            if (cover == 0 && shadow == 0) return DWORD{};
            const auto edge = saturate(1.5f + dist) * (m.frost ? .27f : .43f) * (.34f + .66f * (1 - v));
            return premultiplied(blend(interior, rim, edge), cover, std::min(1.0f, body + edge * .20f), shadow);
        };
        // Between the two corner strips the distance field only affects the top and bottom edges.
        const int strip=std::min(width_ / 2,fringe + s.radius + 2);
        for (int x = 0; x < strip; ++x) row[x] = sample(x);
        std::fill(row + strip, row + width_ - strip, sample(width_ / 2));
        for (int x = width_ - strip; x < width_; ++x) row[x] = sample(x);
    }
}
bool GlassSurface::sync(HWND content, int radius, int fringe, const Material& material, SurfaceInput input, BYTE opacity) {
    RECT contentRect{};
    if (!content || !IsWindowVisible(content) || !GetWindowRect(content, &contentRect)) { hide(); return false; }
    if (!create()) return false;
    const int w = width(contentRect) + fringe * 2, h = height(contentRect) + fringe * 2;
    bool newInput = false;
    if (input != SurfaceInput::none && !input_) {
        WNDCLASSW inputWindow{};
        inputWindow.hInstance = instance(); inputWindow.lpszClassName = inputClass; inputWindow.lpfnWndProc = inputProc;
        inputWindow.style = CS_DBLCLKS;
        inputWindow.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        inputWindow.cbWndExtra = sizeof(LONG_PTR);
        if (RegisterClassW(&inputWindow) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            input_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
                inputClass, L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance(), nullptr);
            if (input_) {
                SetWindowLongPtrW(input_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(content));
                SetWindowLongPtrW(input_, inputModeOffset, static_cast<LONG_PTR>(input));
                newInput = SetLayeredWindowAttributes(input_, 0, 1, LWA_ALPHA) != FALSE;
                if (!newInput) {
                    DestroyWindow(input_);
                    input_ = nullptr;
                }
            }
        }
    }
    const bool inputAboveContent = input == SurfaceInput::aboveContent;
    if (inputAboveContent && !input_) return false;
    const bool repaint = !pixels_ || width_ != w || height_ != h || radius_ != radius || fringe_ != fringe || !(material_ == material);
    if (repaint) {
        if (!allocate(w, h)) return false;
        rasterize({width(contentRect), height(contentRect), radius}, fringe, material);
        material_ = material; radius_ = radius; fringe_ = fringe;
    }
    if((repaint||opacity!=opacity_)&&!updateLayer(contentRect,opacity)){radius_=-1;hide();return false;}
    if (input_) {
        if (!SetWindowPos(input_, inputAboveContent ? HWND_TOPMOST : content,
            contentRect.left, contentRect.top, width(contentRect), height(contentRect),
            SWP_NOACTIVATE | SWP_NOOWNERZORDER | (opacity==255?SWP_SHOWWINDOW:SWP_HIDEWINDOW))) return false;
        if (repaint || newInput) clipSurface(input_, width(contentRect), height(contentRect), radius);
    }
    SetWindowPos(window_, input_ && !inputAboveContent ? input_ : content, contentRect.left - fringe, contentRect.top - fringe, w, h,
        SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    return true;
}
bool GlassSurface::updateLayer(RECT content, BYTE opacity) {
    POINT screen{content.left-fringe_,content.top-fringe_},source{};
    SIZE extent{width_,height_};
    BLENDFUNCTION blend{AC_SRC_OVER,0,opacity,AC_SRC_ALPHA};
    if(!UpdateLayeredWindow(window_,nullptr,&screen,&extent,dc_,&source,0,&blend,ULW_ALPHA))return false;
    opacity_=opacity;
    return true;
}
bool GlassSurface::present(RECT content, BYTE opacity) {
    if(!window_||!pixels_)return false;
    if(opacity!=opacity_){
        if(!updateLayer(content,opacity))return false;
    }else SetWindowPos(window_,nullptr,content.left-fringe_,content.top-fringe_,0,0,
        SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER);
    if(input_&&opacity==255)SetWindowPos(input_,nullptr,content.left,content.top,0,0,
        SWP_NOSIZE|SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER|SWP_SHOWWINDOW);
    else if(input_&&IsWindowVisible(input_))ShowWindow(input_,SW_HIDE);
    return true;
}
HWND GlassSurface::pressedControl() const {
    return input_?reinterpret_cast<HWND>(GetPropW(input_,pressedButton)):nullptr;
}
void GlassSurface::hide() {
    if (window_ && IsWindowVisible(window_)) ShowWindow(window_, SW_HIDE);
    if (input_ && IsWindowVisible(input_)) ShowWindow(input_, SW_HIDE);
}
void GlassSurface::reset() {
    if (input_) DestroyWindow(input_);
    if (window_) DestroyWindow(window_);
    window_ = input_ = nullptr;
    releaseBitmap();
}
}
