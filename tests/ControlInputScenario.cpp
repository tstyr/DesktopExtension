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
}

int main() {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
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
    DestroyWindow(parent);
    return 0;
}
