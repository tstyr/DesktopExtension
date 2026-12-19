#pragma once
#include "core/common.h"

namespace dx::ui {

// This ink is removed by the native content window. It is never a material color.
inline constexpr COLORREF clearInk = RGB(17, 29, 25);
inline constexpr wchar_t immediateSurfaceClick[] = L"DesktopExtension.ImmediateSurfaceClick";
inline constexpr wchar_t surfaceHoverControl[] = L"DesktopExtension.SurfaceHoverControl";
inline constexpr UINT WM_SURFACE_HOVER = WM_APP + 31;
struct Material {
    COLORREF tone{}, shade{}, rim{}, tint{};
    bool light{}, frost{}, opaque{};
    int opacity{97};
    float density{};
    bool operator==(const Material&) const = default;
};
struct SurfaceShape {
    int width{}, height{}, radius{};
    float distance(float x, float y) const;
    bool contains(int x, int y) const;
    HRGN region() const;
};
enum class SurfaceInput { none, behindContent, aboveContent };
class GlassSurface {
public:
    GlassSurface() = default;
    GlassSurface(const GlassSurface&) = delete;
    GlassSurface& operator=(const GlassSurface&) = delete;
    ~GlassSurface();
    bool isInputWindow(HWND window) const { return window && window == input_; }
    HWND pressedControl() const;
    bool sync(HWND content, int radius, int fringe, const Material& material, SurfaceInput input = SurfaceInput::none, BYTE opacity = 255);
    bool present(RECT content, BYTE opacity);
    void hide();
    void reset();
private:
    bool create();
    bool allocate(int width, int height);
    void rasterize(const SurfaceShape& shape, int fringe, const Material& material);
    bool updateLayer(RECT content, BYTE opacity);
    void releaseBitmap();
    HWND window_{};
    HWND input_{};
    HDC dc_{};
    HBITMAP bitmap_{};
    HGDIOBJ previous_{};
    DWORD* pixels_{};
    int width_{}, height_{}, stride_{}, capacityHeight_{}, radius_{}, fringe_{};
    BYTE opacity_{255};
    Material material_{};
};
void clipSurface(HWND window, int width, int height, int radius, bool redraw = true);
}
