#include "../src/services.h"
#include "../src/data_profile.h"
#include "../src/history.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <winrt/base.h>

// The import slot atomicWrite calls through, swapped to reproduce a partial ReplaceFileW failure.
extern "C" void* __imp_ReplaceFileW;

namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void writeFixture(const dx::fs::path& path, std::string_view json) {
    std::ofstream stream(path, std::ios::binary);
    stream.write(json.data(), static_cast<std::streamsize>(json.size()));
    stream.close();
    require(static_cast<bool>(stream), "could not write test fixture");
}

void checkConfig(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto fixture = directory / "input.json";
    const auto exported = directory / "exported.json";
    writeFixture(fixture, R"({"light":true,"uiScale":600,"surfaceOpacity":20,"modules":[3,3,1,2.5,0,10]})");

    dx::Config legacy;
    require(dx::Config::importFrom(fixture, legacy), "could not read legacy settings without schemaVersion");
    require(legacy.light && !legacy.systemTheme, "legacy light mode or its compatibility default changed");
    require(legacy.uiScale == 130 && legacy.surfaceOpacity == 75, "settings limits changed");
    require(legacy.modules == std::vector<int>{3, 1}, "module order, filtering or deduplication changed");
    legacy.city = L"テスト";
    require(legacy.exportTo(exported), "could not export settings");

    dx::Config roundTrip;
    require(dx::Config::importFrom(exported, roundTrip), "could not reimport exported settings");
    require(roundTrip.light && roundTrip.uiScale == legacy.uiScale &&
        roundTrip.surfaceOpacity == legacy.surfaceOpacity && roundTrip.modules == legacy.modules &&
        roundTrip.city == legacy.city, "settings changed during export and import");

    writeFixture(fixture, R"({"schemaVersion":99,"light":false})");
    require(!dx::Config::importFrom(fixture, roundTrip), "unsupported schema was accepted");
    writeFixture(fixture, "{");
    require(!dx::Config::importFrom(fixture, roundTrip), "invalid JSON was accepted");
    require(roundTrip.light && roundTrip.city == legacy.city, "failed import overwrote the current settings");
}

std::string readFixture(const dx::fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    require(static_cast<bool>(stream), "could not read test fixture");
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

void checkProfiles(const dx::fs::path& directory) {
    using dx::DataProfile;
    std::vector<std::wstring> normal{L"--settings"}, development{L"--dev-profile", L"--settings"};
    std::vector<std::wstring> misplaced{L"--settings", L"--dev-profile"}, duplicate{L"--dev-profile", L"--dev-profile"};
    require(dx::takeDataProfile(normal) == DataProfile::product && normal.size() == 1, "product must remain the default");
    require(dx::takeDataProfile(development) == DataProfile::development && development == normal, "explicit prefix was not consumed");
    require(!dx::takeDataProfile(misplaced) && !dx::takeDataProfile(duplicate), "invalid profile flags were accepted");
    require(dx::profileDirectory({}, DataProfile::development).empty(), "missing data root must not select a relative path");

    const auto product = dx::profileDirectory(directory, DataProfile::product);
    const auto dev = dx::profileDirectory(directory, DataProfile::development);
    require(product == directory / "DesktopExtension" && dev == directory / "DesktopExtension.Dev", "profile directories overlap");
    dx::fs::create_directories(product);
    dx::fs::create_directories(dev);
    const std::string legacy = R"({"light":true})";
    writeFixture(product / "settings.json", legacy);
    writeFixture(product / "settings.json.bak", "product backup");
    writeFixture(product / "notification-history.dat", "product history");
    writeFixture(product / "diagnostics.log", "product log");

    dx::Config settings;
    require(dx::Config::importFrom(product / "settings.json", settings) && settings.light,
        "default profile could not read legacy settings");
    writeFixture(dev / "settings.json", R"({"light":false})");
    settings.light = true;
    settings.uiScale = 125;
    require(settings.exportTo(dev / "settings.json"), "could not save development settings");
    dx::Config reloaded;
    require(dx::Config::importFrom(dev / "settings.json", reloaded) && reloaded.light && reloaded.uiScale == 125,
        "development settings did not round-trip");
    require(readFixture(dev / "settings.json.bak") == R"({"light":false})", "development backup missing");
    require(readFixture(product / "settings.json") == legacy &&
        readFixture(product / "settings.json.bak") == "product backup" &&
        readFixture(product / "notification-history.dat") == "product history" &&
        readFixture(product / "diagnostics.log") == "product log", "development save altered product files");
}

std::vector<dx::fs::path> filesContaining(const dx::fs::path& directory, std::wstring_view part) {
    std::vector<dx::fs::path> result;
    for (const auto& entry : dx::fs::directory_iterator(directory))
        if (entry.path().filename().wstring().find(part) != std::wstring::npos) result.push_back(entry.path());
    return result;
}

bool holdReplacement{};
HANDLE heldReplacement{INVALID_HANDLE_VALUE};

// The documented result of ERROR_UNABLE_TO_MOVE_REPLACEMENT_2: the original already has the backup
// name, the new data still has its temporary name and nothing is left at the target.
BOOL WINAPI partialReplace(LPCWSTR replaced, LPCWSTR replacement, LPCWSTR backup, DWORD, LPVOID, LPVOID) {
    MoveFileExW(replaced, backup, MOVEFILE_REPLACE_EXISTING);
    if (holdReplacement) heldReplacement = CreateFileW(replacement, GENERIC_READ, FILE_SHARE_READ, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    SetLastError(ERROR_UNABLE_TO_MOVE_REPLACEMENT_2);
    return FALSE;
}

bool writeWithPartialFailure(const dx::fs::path& path, const std::string& bytes) {
    DWORD protect{};
    require(VirtualProtect(&__imp_ReplaceFileW, sizeof(void*), PAGE_READWRITE, &protect), "could not patch ReplaceFileW");
    void* const original = __imp_ReplaceFileW;
    __imp_ReplaceFileW = reinterpret_cast<void*>(&partialReplace);
    const bool result = dx::atomicWrite(path, bytes, true);
    __imp_ReplaceFileW = original;
    VirtualProtect(&__imp_ReplaceFileW, sizeof(void*), protect, &protect);
    return result;
}

void checkPartialReplace(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto target = directory / "settings.json";
    const auto backup = directory / "settings.json.bak";

    writeFixture(target, "old");
    holdReplacement = false;
    require(writeWithPartialFailure(target, "new"), "partial replace: the new data was not moved into place");
    require(readFixture(target) == "new" && readFixture(backup) == "old", "partial replace: wrong contents");
    require(filesContaining(directory, L".tmp-").empty(), "partial replace: a temporary file was left behind");

    writeFixture(target, "old");
    holdReplacement = true;
    const bool saved = writeWithPartialFailure(target, "new");
    require(heldReplacement != INVALID_HANDLE_VALUE, "could not hold the replacement file");
    CloseHandle(heldReplacement);
    require(!saved, "unmovable replacement: reported success");
    require(readFixture(target) == "old", "unmovable replacement: the previous file was not restored");
    const auto kept = filesContaining(directory, L".tmp-");
    require(kept.size() == 1 && readFixture(kept.front()) == "new", "unmovable replacement: the new data was deleted");
}

void checkMissingSettings(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto path = directory / "settings.json";
    const auto backup = directory / "settings.json.bak";

    std::wstring_view problem;
    auto config = dx::Config::loadFrom(directory, &problem);
    require(config.hideTaskbar && config.reserveTop && !config.light && problem.empty() && !dx::fs::exists(path),
        "an empty directory must give first-run defaults");

    const std::string saved = R"({"light":true,"hideTaskbar":false})";
    writeFixture(backup, saved);
    config = dx::Config::loadFrom(directory, &problem);
    require(config.light && !config.hideTaskbar, "the backup was ignored while settings.json was missing");
    require(!problem.empty() && readFixture(backup) == saved, "the backup was changed or its use not reported");

    writeFixture(path, R"({"uiScale":90})");
    problem = {};
    config = dx::Config::loadFrom(directory, &problem);
    require(config.uiScale == 90 && !config.light && problem.empty(), "settings.json must win over its backup");

    writeFixture(path, "{");
    config = dx::Config::loadFrom(directory, &problem);
    require(config.light && !config.hideTaskbar && !problem.empty(), "damaged settings did not use the backup");
    dx::Config rewritten;
    require(dx::Config::importFrom(path, rewritten) && rewritten.light && readFixture(backup) == saved &&
        filesContaining(directory, L".invalid-").size() == 1, "damaged settings were not set aside and rewritten");

    const auto broken = directory / "broken-backup";
    dx::fs::create_directories(broken);
    writeFixture(broken / "settings.json.bak", "{");
    problem = {};
    config = dx::Config::loadFrom(broken, &problem);
    require(!config.hideTaskbar && !config.reserveTop && !problem.empty(),
        "an unreadable backup without settings.json was not reported or made safe");
    require(!dx::fs::exists(broken / "settings.json") && readFixture(broken / "settings.json.bak") == "{",
        "the unreadable backup was changed");
}

dx::Notice recentNotice(unsigned id) {
    FILETIME now{};
    GetSystemTimeAsFileTime(&now);
    const auto time = (static_cast<ULONGLONG>(now.dwHighDateTime) << 32) | now.dwLowDateTime;
    return {id, static_cast<long long>(time), L"app", L"title", L"body", L"source"};
}

// Every call passes a path: the defaults point at the real profile.
void checkHistory(const dx::fs::path& directory) {
    dx::fs::create_directories(directory);
    const auto file = directory / "notification-history.dat";
    const auto aside = directory / "notification-history.dat.unreadable";

    dx::NoticeHistory fresh;
    require(!fresh.load(file) && !fresh.unreadable, "a missing history is not a failure");
    fresh.entries.push_back(recentNotice(1));
    require(fresh.save(file) && !dx::fs::exists(aside), "could not create the history");

    writeFixture(file, "junk");
    dx::NoticeHistory history;
    require(!history.load(file) && readFixture(file) == "junk", "a damaged history was accepted or changed");
    history.entries.push_back(recentNotice(2));
    require(history.save(file), "could not save after a failed load");
    require(dx::fs::exists(aside) && readFixture(aside) == "junk", "the next save destroyed the unreadable history");
    require(history.save(file) && readFixture(aside) == "junk", "a later save replaced the preserved history");
    dx::NoticeHistory reloaded;
    require(reloaded.load(file) && !reloaded.unreadable && reloaded.entries.size() == 1 &&
        reloaded.entries.front().id == 2, "the new history did not round-trip");

    // A second failure must not replace the first copy, which may be the larger one.
    const auto second = directory / "notification-history.dat.unreadable-1";
    writeFixture(file, "more junk");
    dx::NoticeHistory again;
    require(!again.load(file) && again.save(file), "could not save after a second failed load");
    require(readFixture(aside) == "junk" && dx::fs::exists(second) && readFixture(second) == "more junk",
        "a second failure replaced the preserved history");

    // Locked at logon: it can be neither read nor moved, so it must survive until it can be moved.
    writeFixture(file, "locked");
    HANDLE lock = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    require(lock != INVALID_HANDLE_VALUE, "could not lock the history");
    dx::NoticeHistory locked;
    const bool loaded = locked.load(file);
    locked.entries.push_back(recentNotice(3));
    const bool replaced = locked.save(file);
    CloseHandle(lock);
    require(!loaded && !replaced && readFixture(file) == "locked", "a locked history was replaced");
    const auto third = directory / "notification-history.dat.unreadable-2";
    require(locked.save(file) && dx::fs::exists(third) && readFixture(third) == "locked",
        "a history that was locked during load was not preserved");

    dx::NoticeHistory::eraseFile(file);
    require(!dx::fs::exists(file) && filesContaining(directory, L".unreadable").empty(),
        "erasing the history left a copy");

    // Erasing after a failed load leaves nothing to set aside, so the next save must still work.
    writeFixture(file, "junk");
    dx::NoticeHistory stale;
    require(!stale.load(file), "a damaged history was accepted");
    dx::NoticeHistory::eraseFile(file);
    require(stale.save(file) && dx::fs::exists(file) && !dx::fs::exists(aside), "an erased history blocked the next save");
    dx::NoticeHistory::eraseFile(file);

    const auto age = [](const dx::fs::path& copy, int days) {
        writeFixture(copy, "preserved");
        dx::fs::last_write_time(copy, dx::fs::file_time_type::clock::now() - std::chrono::hours(24 * days));
    };
    // Each copy expires on its own.
    for (const bool firstExpires : {true, false}) {
        age(aside, firstExpires ? 8 : 6);
        age(second, firstExpires ? 6 : 8);
        dx::NoticeHistory().load(file);
        require(dx::fs::exists(firstExpires ? second : aside), "a preserved history was removed too early");
        require(!dx::fs::exists(firstExpires ? aside : second), "a preserved history outlived the seven days");
    }
}

void checkWriteLoss(const dx::fs::path& directory) {
    dx::fs::remove_all(directory); // Leftovers from an earlier run would satisfy the checks.
    checkPartialReplace(directory / "replace");
    checkMissingSettings(directory / "settings");
    checkHistory(directory / "history");
}

}

int wmain(int argc, wchar_t** argv) {
    const bool profiles = argc == 3 && std::wstring_view(argv[2]) == L"--profiles";
    if (argc != 2 && !profiles) {
        std::fputs("Usage: ConfigScenario <test-output-directory> [--profiles]\n", stderr);
        return 2;
    }
    try {
        winrt::init_apartment();
        if (profiles) checkProfiles(argv[1]);
        else {
            checkConfig(argv[1]);
            checkWriteLoss(dx::fs::path(argv[1]) / "write-loss");
        }
        winrt::uninit_apartment();
    } catch (const winrt::hresult_error& error) {
        std::fprintf(stderr, "ConfigScenario: WinRT error 0x%08lX\n",
            static_cast<unsigned long>(error.code().value));
        return 1;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "ConfigScenario: %s\n", error.what());
        return 1;
    }
    return 0;
}
