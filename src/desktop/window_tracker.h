#pragma once
#include "core/common.h"
#include <shobjidl.h>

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
bool knownGame(HWND foreground, const std::wstring& include, const std::wstring& exclude);
}
