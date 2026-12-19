#include "recovery/recovery.h"
#include "core/data_profile.h"
#include "recovery/recovery_journal.h"
#include "core/storage.h"
#include <sstream>

namespace dx {
namespace {
ULONGLONG createdAt(HANDLE process) {
    FILETIME time{}, exit{}, kernel{}, user{};
    if (!GetProcessTimes(process, &time, &exit, &kernel, &user)) return 0;
    return (static_cast<ULONGLONG>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
}
DWORD sessionId() {
    DWORD session{};
    ProcessIdToSessionId(GetCurrentProcessId(), &session);
    return session;
}
fs::path journal() {
    // Older builds and standalone recovery use the same session journal.
    const auto& folder = profileDataPath(DataProfile::product);
    return folder.empty() ? fs::path{} : folder / (L"taskbar-" + std::to_wstring(sessionId()) + L".state");
}
struct JournalLock {
    HANDLE handle{CreateMutexW(nullptr, FALSE, L"Local\\DesktopExtension.TaskbarJournal")};
    bool locked{};
    explicit JournalLock(DWORD wait = 1500) {
        if (handle) {
            DWORD result = WaitForSingleObject(handle, wait);
            locked = result == WAIT_OBJECT_0 || result == WAIT_ABANDONED;
        }
    }
    ~JournalLock() { if (locked) ReleaseMutex(handle); if (handle) CloseHandle(handle); }
};
std::wstring eventName(DWORD pid, ULONGLONG created, const wchar_t* suffix) {
    return L"Local\\DesktopExtension." + std::to_wstring(pid) + L"." + std::to_wstring(created) + suffix;
}
bool taskbarClass(HWND window) {
    wchar_t name[64]{};
    GetClassNameW(window, name, static_cast<int>(std::size(name)));
    return std::wstring_view(name) == L"Shell_TrayWnd" || std::wstring_view(name) == L"Shell_SecondaryTrayWnd";
}
std::vector<HWND> trays() {
    std::vector<HWND> result;
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        if (taskbarClass(window)) reinterpret_cast<std::vector<HWND>*>(data)->push_back(window);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&result));
    return result;
}
Tray stamp(HWND window) {
    DWORD pid{}; GetWindowThreadProcessId(window, &pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    auto created = process ? createdAt(process) : 0;
    if (process) CloseHandle(process);
    return {reinterpret_cast<UINT_PTR>(window), pid, created};
}
bool stillRecorded(const Tray& original) {
    HWND window = reinterpret_cast<HWND>(original.window);
    if (!taskbarClass(window)) return false;
    const Tray current = stamp(window);
    return current.pid == original.pid && current.created && current.created == original.created;
}
// Every show is requested before one shared wait, so a stalled tray neither stops nor delays the others.
std::vector<HWND> reveal(const std::vector<HWND>& windows) {
    std::vector<HWND> requested, hidden;
    for (HWND window : windows) {
        // An earlier asynchronous hide may still be queued while the window appears visible.
        if (ShowWindowAsync(window, SW_SHOWNA)) requested.push_back(window);
        else if (IsWindow(window)) hidden.push_back(window);
    }
    const auto waiting = [](HWND window) { return IsWindow(window) && !IsWindowVisible(window); };
    for (int i=0;i<80&&std::any_of(requested.begin(), requested.end(), waiting);++i) Sleep(25);
    for (HWND window : requested) if (waiting(window)) hidden.push_back(window);
    return hidden;
}
}
bool taskbarVisible() {
    auto windows = trays();
    return std::any_of(windows.begin(), windows.end(), [](HWND hwnd) { return IsWindowVisible(hwnd); });
}
bool restoreTaskbar(bool explicitlyRequested, DWORD lockWait) {
    JournalLock lock(lockWait);
    if (!lock.locked) return false;
    const auto path = journal();
    // Without a journal location nothing can have been hidden through it.
    const auto contents = path.empty() ? Journal{JournalStatus::missing, {}} : readJournal(path);
    if (contents.status == JournalStatus::unreadable) log(L"Taskbar journal unreadable; kept");
    const auto result = restoreJournal(contents, explicitlyRequested, {stillRecorded, trays, reveal});
    if (explicitlyRequested && result.revealed) log(L"Taskbar shown by explicit recovery");
    if (contents.status == JournalStatus::corrupt && result.action == JournalAction::keep) log(L"Taskbar journal corrupt; kept");
    if (result.action == JournalAction::keep) return result.restored;
    const bool settled = settleJournal(path, result.action);
    if (result.action == JournalAction::remove) {
        if (settled) log(L"Taskbar journal restored");
        return settled && result.restored;
    }
    // The trays are visible, so a failed rename must not go on blocking startup or recovery.
    log(settled ? L"Damaged taskbar journal quarantined" : L"Damaged taskbar journal could not be renamed");
    return result.restored;
}
std::wstring shellFingerprint() {
    std::wstring result;
    for (HWND window : trays()) {
        auto current = stamp(window);
        result += std::to_wstring(current.pid) + L"/" + std::to_wstring(current.created) + L"/" + std::to_wstring(current.window) + L";";
    }
    return result;
}
bool Recovery::start() {
    if (guard_) { if (healthy()) return true; stop(); } // Release an exited guard before launching another.
    const DWORD pid = GetCurrentProcessId();
    const auto created = createdAt(GetCurrentProcess());
    auto readyName = eventName(pid, created, L".ready");
    auto pulseName = eventName(pid, created, L".pulse");
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, readyName.c_str());
    pulse_ = CreateEventW(nullptr, FALSE, FALSE, pulseName.c_str());
    wchar_t exe[32768]{}; GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
    std::wstring command = L"\"" + std::wstring(exe) + L"\" ";
    if (dataProfile() == DataProfile::development) command += std::wstring(developmentProfileOption) + L" ";
    command += L"--guard " + std::to_wstring(pid) + L" " + std::to_wstring(created);
    STARTUPINFOW startup{sizeof(startup)}; PROCESS_INFORMATION child{};
    bool ok = ready && pulse_ && CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
        nullptr, &startup, &child);
    if (ok) {
        guard_ = child.hProcess;
        CloseHandle(child.hThread);
        HANDLE wait[]{ready, guard_};
        ok = WaitForMultipleObjects(2, wait, FALSE, 1500) == WAIT_OBJECT_0 && healthy();
    }
    if (ready) CloseHandle(ready);
    if (!ok) stop();
    return ok;
}
bool Recovery::hideTaskbar() {
    if (!healthy()) return false;
    const auto path = journal();
    if (path.empty()) return false;
    JournalLock lock;
    if (!lock.locked || GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return false;
    std::vector<HWND> changes;
    std::ostringstream output;
    output << "DesktopExtension taskbar 1\n";
    for (HWND window : trays()) {
        if (!IsWindowVisible(window)) continue;
        auto target = stamp(window);
        if (!target.created) return false;
        output << target.window << ' ' << target.pid << ' ' << target.created << '\n';
        changes.push_back(window);
    }
    if (changes.empty() || !atomicWrite(path, output.str())) return false;
    bool ok = true;
    for (HWND window : changes) ok = ShowWindowAsync(window, SW_HIDE) && ok;
    if (ok) log(L"Taskbar hide requested under guard");
    return ok;
}
void Recovery::heartbeat() const { if (pulse_) SetEvent(pulse_); }
bool Recovery::healthy() const { return guard_ && WaitForSingleObject(guard_, 0) == WAIT_TIMEOUT; }
void Recovery::stop() {
    if (guard_) { CloseHandle(guard_); guard_ = nullptr; }
    if (pulse_) { CloseHandle(pulse_); pulse_ = nullptr; }
}
Recovery::~Recovery() { stop(); }
int runGuard(DWORD pid, ULONGLONG created) {
    HANDLE owner = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!owner) return 2;
    if (createdAt(owner) != created) { CloseHandle(owner); return 2; }
    HANDLE ready = OpenEventW(EVENT_MODIFY_STATE, FALSE, eventName(pid, created, L".ready").c_str());
    HANDLE pulse = OpenEventW(SYNCHRONIZE, FALSE, eventName(pid, created, L".pulse").c_str());
    if (!ready || !pulse) {
        if (ready) CloseHandle(ready);
        if (pulse) CloseHandle(pulse);
        CloseHandle(owner);
        return 2;
    }
    // Windows ends processes from high shutdown levels to low, and they start at 0x280. Below that, the
    // guard comes after the app and other programs, so a session end one of them cancels should leave it.
    if (!SetProcessShutdownParameters(0x100, SHUTDOWN_NORETRY)) log(L"Guard shutdown order unchanged");
    SetEvent(ready);
    CloseHandle(ready);
    HANDLE wait[]{owner, pulse};
    int missed = 0;
    for (;;) {
        DWORD result = WaitForMultipleObjects(2, wait, FALSE, 5000);
        if (result == WAIT_OBJECT_0 || result == WAIT_FAILED) break;
        missed = result == WAIT_TIMEOUT ? missed + 1 : 0;
        if (missed >= 3) {
            log(L"Guard heartbeat timeout");
            restoreTaskbar();
            break;
        }
    }
    bool ok = false;
    for (int i = 0; i < 3 && !(ok = restoreTaskbar()); ++i) Sleep(250);
    CloseHandle(pulse); CloseHandle(owner);
    return ok ? 0 : 3;
}
}
