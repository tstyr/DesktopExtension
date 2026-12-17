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
bool restoreTaskbar(bool explicitlyRequested=false);
int runGuard(DWORD pid, ULONGLONG created);
bool taskbarVisible();
std::wstring shellFingerprint();
}
