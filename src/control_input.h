#pragma once
#include <windows.h>

// Which common-control notification codes stand for one physical input.
namespace dx {
// A BS_NOTIFY button reports the second press of a double-click as BN_DOUBLECLICKED and sends
// nothing on its release, so each code is one press. Focus notifications are not presses.
constexpr bool buttonPressed(int code) { return code == BN_CLICKED || code == BN_DOUBLECLICKED; }
}
