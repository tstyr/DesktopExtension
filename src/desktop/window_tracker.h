#pragma once
#include "core/common.h"
#include <shobjidl.h>

namespace dx {
struct WindowEntry {
    HWND hwnd{};
    std::wstring title;
    std::wstring path;
    RECT bounds{};
    bool followsWorkArea{}; // Maximized or snapped: Windows resizes it with the work area.
};
class WindowTracker {
public:
    void start(HWND target);
    void stop();
    void refresh();
    // ignoreFollowing: such a window moves out of the way once its work area shrinks.
    bool overlaps(RECT area, bool ignoreFollowing = false) const;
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
