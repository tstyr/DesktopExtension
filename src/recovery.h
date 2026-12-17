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
int runGuard(DWORD pid, ULONGLONG created);
bool taskbarVisible();
std::wstring shellFingerprint();
}
