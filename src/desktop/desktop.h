#pragma once
#include "core/common.h"
#include <d3d11.h>
#include <dxgi1_2.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfmediaengine.h>

namespace dx {
struct WindowEntry {
    HWND hwnd{};
    std::wstring title;
    std::wstring path;
    RECT bounds{};
};
class WindowTracker {
public:
    void start(HWND target);
    void stop();
    void refresh();
    bool overlaps(RECT area) const;
    bool fullscreen(HWND foreground) const;
    const std::vector<WindowEntry>& entries() const { return entries_; }
    ~WindowTracker() { stop(); }
private:
    std::vector<WindowEntry> entries_;
    ComPtr<IVirtualDesktopManager> desktops_;
    std::vector<HWINEVENTHOOK> hooks_;
};
class DesktopHost {
public:
    static HWND attach(HWND child, RECT display);
    static void inspect();
};
class Wallpaper {
public:
    explicit Wallpaper(HWND owner) : owner_(owner) {}
    ~Wallpaper() { close(); }
    bool open(const std::wstring& path, RECT monitor);
    void close();
    void show(bool value);
    bool reconnect(RECT display);
    void updatePolicy(bool suspend, ULONGLONG now);
    void render();
    bool event(UINT event, DWORD detail);
    bool matches(HWND child) const { return child_ && child_ == child; }
    bool active() const { return child_ != nullptr; }
    bool paused() const { return paused_; }
    bool loaded() const { return loaded_; }
    std::wstring status() const { return status_; }
    static HRESULT staticImage(const std::wstring& path, HMONITOR monitor);
private:
    HWND owner_{}, child_{}, parent_{};
    bool started_{}, loaded_{}, paused_{true};
    ULONGLONG resumeAt_{}, frames_{};
    std::wstring status_;
    ComPtr<ID3D11Device> device_;
    ComPtr<IDXGISwapChain1> swap_;
    ComPtr<IMFDXGIDeviceManager> manager_;
    ComPtr<IMFMediaEngine> engine_;
};
bool knownGame(HWND foreground, const std::wstring& include, const std::wstring& exclude); 
HRESULT defaultVolume(float& volume, bool& muted, const float* setVolume = nullptr, const bool* setMute = nullptr);
std::wstring outputDevices(); 
}
