#pragma once
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <dwmapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace dx {
using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
inline constexpr UINT WM_TRACK = WM_APP + 1;
inline constexpr UINT WM_SERVICE = WM_APP + 2;
inline constexpr UINT WM_GUARD = WM_APP + 3;
inline constexpr UINT WM_VIDEO = WM_APP + 4;
inline constexpr wchar_t barClass[] = L"DesktopExtension.Bar";
inline constexpr wchar_t panelClass[] = L"DesktopExtension.Panel";
inline int dip(int value, UINT dpi) { return MulDiv(value, dpi, 96); }
inline UINT scaledDpi(UINT dpi, int percent) { return static_cast<UINT>(MulDiv(dpi, percent, 100)); }
// Client pixels in the layout units that App::p() scales back to pixels, interface scale included.
inline int layoutUnits(int pixels, UINT dpi, int percent) { return MulDiv(pixels, 96, static_cast<int>(scaledDpi(dpi, percent))); }
inline ULONGLONG ticks() { return GetTickCount64(); }
inline int width(RECT r) { return r.right - r.left; }
inline int height(RECT r) { return r.bottom - r.top; }
inline std::wstring errorHex(HRESULT value) {
    wchar_t text[16]; swprintf_s(text, L"0x%08lX", static_cast<unsigned long>(value)); return text;
}
inline bool rectOverlap(RECT a, RECT b) { RECT r{}; return IntersectRect(&r, &a, &b) != FALSE; }
inline std::wstring windowClassName(HWND window) {
    wchar_t name[96]{}; GetClassNameW(window, name, static_cast<int>(std::size(name))); return name;
}
inline std::wstring windowText(HWND window) {
    wchar_t text[1024]{}; GetWindowTextW(window, text, static_cast<int>(std::size(text))); return text;
}
inline std::wstring processPath(HWND window) {
    DWORD pid{}; GetWindowThreadProcessId(window, &pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    std::wstring result;
    if (process) {
        wchar_t path[32768]; DWORD count = static_cast<DWORD>(std::size(path));
        if (QueryFullProcessImageNameW(process, 0, path, &count)) result.assign(path, count);
        CloseHandle(process);
    }
    return result;
}
inline bool equal(std::wstring_view a, std::wstring_view b) {
    return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}
inline HINSTANCE instance() { return GetModuleHandleW(nullptr); }
}
