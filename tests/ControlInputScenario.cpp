#include <windows.h>
#include <commctrl.h>
#include "../src/control_input.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>

// Drives real common controls with sent messages. Their parent is a message-only window,
// so nothing is ever shown and no desktop state is read or changed.
namespace {
std::vector<int> buttonCodes;
std::vector<int> scrollCodes;

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

LRESULT CALLBACK parentProc(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_COMMAND && l) {
        buttonCodes.push_back(HIWORD(w));
        return 0;
    }
    if (message == WM_HSCROLL && l) {
        scrollCodes.push_back(LOWORD(w));
        return 0;
    }
    return DefWindowProcW(window, message, w, l);
}

void checkButtonPresses(HWND parent) {
    const auto button = CreateWindowExW(0, WC_BUTTONW, L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW | BS_NOTIFY,
        0, 0, 40, 40, parent, reinterpret_cast<HMENU>(1), GetModuleHandleW(nullptr), nullptr);
    require(button != nullptr, "button creation failed");
    const auto presses = [] {
        return std::count_if(buttonCodes.begin(), buttonCodes.end(), dx::buttonPressed);
    };
    const auto mouse = [&](UINT down) {
        buttonCodes.clear();
        SendMessageW(button, down, MK_LBUTTON, MAKELPARAM(10, 10));
        SendMessageW(button, WM_LBUTTONUP, 0, MAKELPARAM(10, 10));
        return presses();
    };
    require(mouse(WM_LBUTTONDOWN) == 1, "a click must be one press");
    require(mouse(WM_LBUTTONDBLCLK) == 1, "the second press of a double-click must be one press");

    buttonCodes.clear();
    SendMessageW(button, WM_KEYDOWN, VK_SPACE, 0);
    SendMessageW(button, WM_KEYUP, VK_SPACE, 0);
    require(presses() == 1, "Space must be one press");

    buttonCodes.clear();
    SendMessageW(button, WM_SETFOCUS, 0, 0);
    SendMessageW(button, WM_KILLFOCUS, 0, 0);
    require(!buttonCodes.empty() && presses() == 0, "focus notifications must not press the button");
    DestroyWindow(button);
}

void checkChildAtPoint(HWND parent) {
    const auto make = [&](int x, int id) {
        const auto child = CreateWindowExW(0, WC_BUTTONW, L"", WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
            x, 0, 40, 40, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        require(child != nullptr, "button creation failed");
        return child;
    };
    const auto left = make(0, 11), right = make(100, 12), cover = make(0, 13);
    require(SetWindowPos(cover, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE) != FALSE,
        "z-order change failed");
    const auto centre = [](HWND child) {
        RECT bounds{};
        require(GetWindowRect(child, &bounds) != FALSE, "button bounds unavailable");
        return POINT{(bounds.left + bounds.right) / 2, (bounds.top + bounds.bottom) / 2};
    };
    require(dx::childAt(parent, centre(right)) == right, "a point inside a child must find it");
    require(dx::childAt(parent, centre(left)) == cover, "the topmost child must win");
    ShowWindow(cover, SW_HIDE);
    require(dx::childAt(parent, centre(left)) == left, "a hidden child must be skipped");
    EnableWindow(left, FALSE);
    require(dx::childAt(parent, centre(left)) == nullptr, "a disabled child must be skipped");
    POINT outside = centre(right);
    outside.x += 200;
    require(dx::childAt(parent, outside) == nullptr, "a point outside every child must find nothing");
    for (const auto child : {left, right, cover}) DestroyWindow(child);
}

void checkSeekRequests(HWND parent) {
    const auto slider = CreateWindowExW(0, TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | TBS_NOTICKS,
        0, 0, 280, 31, parent, reinterpret_cast<HMENU>(2), GetModuleHandleW(nullptr), nullptr);
    require(slider != nullptr, "trackbar creation failed");
    SendMessageW(slider, TBM_SETRANGE, FALSE, MAKELPARAM(0, 1000));
    SendMessageW(slider, TBM_SETLINESIZE, 0, 10);
    SendMessageW(slider, TBM_SETPAGESIZE, 0, 100);
    // Returns how many seeks one input asks for, starting from the middle of the track.
    const auto seeks = [&](auto input) {
        SendMessageW(slider, TBM_SETPOS, TRUE, 500);
        scrollCodes.clear();
        input();
        require(SendMessageW(slider, TBM_GETPOS, 0, 0) != 500, "the input must move the thumb");
        return std::count_if(scrollCodes.begin(), scrollCodes.end(), dx::seekRequested);
    };
    for (const int notch : {WHEEL_DELTA, -WHEEL_DELTA})
        require(seeks([&] { SendMessageW(slider, WM_MOUSEWHEEL, MAKEWPARAM(0, notch), 0); }) == 1,
            "one wheel notch must seek once");
    for (const WPARAM key : {VK_LEFT, VK_RIGHT, VK_PRIOR, VK_NEXT, VK_HOME, VK_END})
        require(seeks([&] {
            SendMessageW(slider, WM_KEYDOWN, key, 0);
            SendMessageW(slider, WM_KEYUP, key, 0);
        }) == 1, "one key press must seek once");
    DestroyWindow(slider);
}
}

int main() {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES};
    require(InitCommonControlsEx(&controls) != FALSE, "common controls are unavailable");
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpfnWndProc = parentProc;
    type.lpszClassName = L"DesktopExtension.Test.ControlInput";
    require(RegisterClassW(&type) != 0, "window class registration failed");
    const auto parent = CreateWindowExW(0, type.lpszClassName, L"", 0, 0, 0, 0, 0,
        HWND_MESSAGE, nullptr, type.hInstance, nullptr);
    require(parent != nullptr, "message-only window creation failed");
    checkButtonPresses(parent);
    checkSeekRequests(parent);
    checkChildAtPoint(parent);
    DestroyWindow(parent);
    return 0;
}
