#pragma once
#include <windows.h>
#include <commctrl.h>

// Which common-control notification codes stand for one physical input.
namespace dx {
// A BS_NOTIFY button reports the second press of a double-click as BN_DOUBLECLICKED and sends
// nothing on its release, so each code is one press. Focus notifications are not presses.
constexpr bool buttonPressed(int code) { return code == BN_CLICKED || code == BN_DOUBLECLICKED; }

// The media seek bar handles mouse drags itself and seeks on release. The native trackbar still
// handles the keys and the wheel; a wheel notch sends TB_THUMBPOSITION and nothing else.
constexpr bool seekRequested(int code) {
    return code == TB_LINEUP || code == TB_LINEDOWN || code == TB_PAGEUP || code == TB_PAGEDOWN ||
        code == TB_TOP || code == TB_BOTTOM || code == TB_THUMBPOSITION;
}
}
