#include "../src/recovery.h"
#include "../src/data_profile.h"

#include <cstdio>
#include <stdexcept>

// Recovery::start() launches this executable again as the guard. The stand-in only answers
// the ready/pulse protocol: nothing here reads the journal or touches a taskbar.

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::wstring launchesName(const std::wstring& pid) { return L"Local\\DesktopExtension.GuardScenario." + pid; }

int standInGuard(const std::wstring& pid, const std::wstring& created) {
    const auto name = L"Local\\DesktopExtension." + pid + L"." + created;
    HANDLE owner = OpenProcess(SYNCHRONIZE, FALSE, std::stoul(pid));
    HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, (name + L".ready").c_str());
    HANDLE pulse = OpenEventW(SYNCHRONIZE, FALSE, (name + L".pulse").c_str());
    HANDLE launches = OpenSemaphoreW(SEMAPHORE_MODIFY_STATE, FALSE, launchesName(pid).c_str());
    if (!owner || !ready || !pulse || !launches || !ReleaseSemaphore(launches, 1, nullptr) || !SetEvent(ready)) return 2;
    HANDLE wait[]{owner, pulse};
    WaitForMultipleObjects(2, wait, FALSE, 10000); // Exit on the first heartbeat. Process exit closes the handles.
    return 0;
}

void checkGuardRestart() {
    HANDLE launches = CreateSemaphoreW(nullptr, 0, 8, launchesName(std::to_wstring(GetCurrentProcessId())).c_str());
    require(launches != nullptr, "could not create the launch counter");
    const auto launched = [&] {
        int count = 0;
        while (WaitForSingleObject(launches, 0) == WAIT_OBJECT_0) ++count;
        return count;
    };
    dx::Recovery recovery;
    require(recovery.start() && recovery.healthy() && launched() == 1, "guard did not start");
    require(recovery.start() && launched() == 0, "a running guard was not reused");
    recovery.heartbeat();
    for (int i = 0; i < 200 && recovery.healthy(); ++i) Sleep(25);
    require(!recovery.healthy(), "guard did not exit");
    require(recovery.start() && recovery.healthy() && launched() == 1, "an exited guard was not replaced");
    recovery.heartbeat();
    recovery.stop();
    require(!recovery.healthy(), "stopped guard still reported healthy");
    CloseHandle(launches);
}

void checkSessionEnd() {
    // The query takes no restore result, so a failed restore is recorded like a successful one.
    bool hidden = true, pending = false;
    dx::querySessionEnd(hidden, pending);
    require(!hidden && pending, "a hidden taskbar was not recorded at query time");
    dx::querySessionEnd(hidden, pending);
    require(pending, "a repeated query dropped the pending hide");
    require(dx::cancelSessionEnd(hidden, pending, false) && !pending, "a cancelled session end did not hide again");
    require(!dx::cancelSessionEnd(hidden, pending, false), "a cancelled session end hid twice");

    pending = true;
    require(!dx::cancelSessionEnd(false, pending, true) && !pending, "a show request did not suppress the hide");
    pending = true;
    require(!dx::cancelSessionEnd(true, pending, false) && !pending, "a new hide was restored and hidden again");

    dx::querySessionEnd(hidden, pending);
    require(!dx::cancelSessionEnd(hidden, pending, false), "a shown taskbar was hidden after a cancel");
}
}

int wmain(int argc, wchar_t** argv) {
    std::vector<std::wstring> args(argv + 1, argv + argc);
    const auto profile = dx::takeDataProfile(args);
    try {
        if (profile == dx::DataProfile::development && args.size() == 3 && args[0] == L"--guard")
            return standInGuard(args[1], args[2]);
        if (args.size() == 1 && args[0] == L"--session-end") {
            checkSessionEnd();
            return 0;
        }
        // An explicit switch keeps an unexpected guard command line from starting the test again.
        if (args.size() != 1 || args[0] != L"--restart") {
            std::fputs("Usage: GuardScenario --restart | --session-end\n", stderr);
            return 2;
        }
        dx::setDataProfile(dx::DataProfile::development);
        checkGuardRestart();
    } catch (const std::exception& error) {
        std::fprintf(stderr, "GuardScenario: %s\n", error.what());
        return 1;
    }
    return 0;
}
