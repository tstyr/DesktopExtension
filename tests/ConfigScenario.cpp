#include "../src/services.h"
#include "../src/data_profile.h"
#include "../src/history.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <winrt/base.h>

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

// In memory only: load, save and eraseFile would reach the real profile.
void checkHistoryRemoval() {
    FILETIME clock{};
    GetSystemTimeAsFileTime(&clock);
    const auto now = static_cast<long long>((static_cast<ULONGLONG>(clock.dwHighDateTime) << 32) | clock.dwLowDateTime);

    dx::NoticeHistory history;
    std::vector<dx::NoticeKey> removed;
    for (unsigned id = 1; id <= 500; ++id) {
        history.entries.push_back({id, now, L"app", L"title", L"", L""});
        if (id > 1) removed.emplace_back(id, now);
    }
    removed.emplace_back(2u, now);
    history.remove(removed);
    require(history.entries.size() == 1 && history.entries.front().id == 1, "batch removal kept or lost the wrong entries");
    require(history.ignored.size() == 499, "removed notices must be ignored exactly once");
    require(!history.accept({2, now, L"app", L"title", L"", L""}), "a removed notice was accepted again");
    require(history.accept({2, now + 1, L"app", L"title", L"", L""}), "a reused id was rejected");

    std::vector<dx::NoticeKey> more;
    for (unsigned id = 1001; id <= 1600; ++id) more.emplace_back(id, now);
    history.remove(more);
    require(history.ignored.size() == 1000 && history.ignored.back() == more.back(),
        "the ignored list must keep its newest 1000 entries");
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
        else { checkConfig(argv[1]); checkHistoryRemoval(); }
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
