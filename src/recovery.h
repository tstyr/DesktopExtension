#pragma once
#include "common.h"

namespace dx {
class Recovery {
public:
    bool start();
    bool hideTaskbar();
    void heartbeat() const;
    bool healthy() const;
    void stop();
    ~Recovery();
private:
    HANDLE guard_{}, pulse_{};
};
// lockWait is raised only by callers without UI that can afford to wait for another restore.
bool restoreTaskbar(bool explicitlyRequested=false, DWORD lockWait=1500);
// WM_QUERYENDSESSION, after its restore attempt. The end may still be cancelled, and a failed restore
// can still have shown a tray, so the result does not count: a hidden taskbar is no longer treated as
// hidden and is recorded for hiding again. A repeated query keeps the record.
constexpr void querySessionEnd(bool& shellHidden, bool& sessionRehide) {
    sessionRehide = sessionRehide || shellHidden;
    shellHidden = false;
}
// Cancelled session end. True: restore again (a failed restore leaves the journal, which refuses a new
// hide), then hide. A show request (temporaryTray) or a new hide since the query takes precedence.
constexpr bool cancelSessionEnd(bool shellHidden, bool& sessionRehide, bool temporaryTray) {
    const bool rehide = sessionRehide && !shellHidden && !temporaryTray;
    sessionRehide = false;
    return rehide;
}
int runGuard(DWORD pid, ULONGLONG created);
bool taskbarVisible();
std::wstring shellFingerprint();
}
