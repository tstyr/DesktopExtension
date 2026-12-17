#include "../src/services.h"
#include "../src/config_effects.h"
#include "../src/data_profile.h"

#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <tuple>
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

std::string readFixture(const dx::fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    require(static_cast<bool>(stream), "could not read test fixture");
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

void checkStoredValues(const dx::fs::path& directory) {
    const auto fixture = directory / "input.json";
    const auto exported = directory / "exported.json";

    dx::Config current;
    current.city = L"keep";
    for (const auto json : {R"({})", R"({"name":"other-tool","version":"1.0"})"}) {
        writeFixture(fixture, json);
        require(!dx::Config::importFrom(fixture, current, true), "a file without any setting was imported");
        require(current.city == L"keep", "a rejected import overwrote the current settings");
        dx::Config stored;
        require(dx::Config::importFrom(fixture, stored), "startup loading of settings.json changed");
    }
    for (const auto json : {R"({"schemaVersion":1})", R"({"light":true})"}) {
        writeFixture(fixture, json);
        require(dx::Config::importFrom(fixture, current, true), "a settings file was rejected");
    }

    for (const auto [stored, loaded] : {std::pair{32, 32}, std::pair{40, 32}, std::pair{10, 16}}) {
        dx::Config corner;
        corner.corner = stored;
        require(corner.exportTo(exported) && dx::Config::importFrom(exported, corner), "corner fixture failed");
        require(corner.corner == loaded, "corner radius does not match the 16..32 slider");
    }

    const dx::Config defaults;
    require(defaults.pins.size() == 2 && defaults.pins[0].ends_with(L"explorer.exe") &&
        defaults.pins[1].ends_with(L"notepad.exe"), "first run and reset must have the default pins");
    dx::Config pins;
    writeFixture(fixture, R"({"light":true})");
    require(dx::Config::importFrom(fixture, pins) && pins.pins == defaults.pins, "file without pins lost the defaults");
    writeFixture(fixture, R"({"pins":[]})");
    require(dx::Config::importFrom(fixture, pins) && pins.pins.empty(), "removed pins came back");
    require(pins.exportTo(exported) && dx::Config::importFrom(exported, pins) && pins.pins.empty(),
        "removed pins came back after saving");
}

void checkSafeModeSave(const dx::fs::path& directory) {
    // A fresh folder: files set aside by an earlier run would be counted again.
    const auto folder = directory / "safe-save";
    dx::fs::remove_all(folder);
    dx::fs::create_directories(folder);
    const auto settings = folder / "settings.json";
    const auto backup = folder / "settings.json.bak";
    const auto setAside = [&] {
        std::vector<std::string> contents;
        for (const auto& entry : dx::fs::directory_iterator(folder))
            if (entry.path().filename().wstring().starts_with(L"settings.json.invalid-"))
                contents.push_back(readFixture(entry.path()));
        return contents;
    };
    const std::string good = R"({"persistNotices":true})";

    require(!dx::Config::stored(settings).persistNotices, "no settings must mean no saved history");
    writeFixture(backup, good);
    writeFixture(settings, "{");
    require(dx::Config::stored(settings).persistNotices, "unreadable settings must fall back to the backup");

    require(dx::Config{}.replaceFile(settings), "could not replace unreadable settings");
    require(readFixture(backup) == good, "unreadable settings replaced the last good backup");
    require(setAside() == std::vector<std::string>{"{"}, "unreadable settings were not set aside");
    require(!dx::Config::stored(settings).persistNotices, "readable settings must win over the backup");

    const auto replaced = readFixture(settings);
    require(dx::Config{}.replaceFile(settings) && readFixture(backup) == replaced, "readable settings must become the backup");
    require(setAside().size() == 1, "readable settings were set aside");
}

void checkEffects() {
    const dx::Config defaults;
    for (const auto [stored, requested, kept] : {std::tuple{false, false, false}, std::tuple{false, true, true},
            std::tuple{true, false, true}, std::tuple{true, true, true}}) {
        dx::Config file, next;
        file.persistNotices = stored;
        next.persistNotices = requested;
        dx::keepSavedHistory(file, next);
        require(next.persistNotices == kept, "safe mode must keep the stored history setting on");
    }

    const auto none = dx::configEffects(defaults, defaults);
    require(!none.history && !none.eraseHistory && !none.notifications && !none.display && !none.reserve &&
        !none.hideTaskbar && !none.clocks, "unchanged settings must not re-apply anything");

    dx::Config active;
    active.persistNotices = active.notificationAccess = true;
    active.uiScale = 120;
    active.reserveTop = active.hideTaskbar = active.showAdditionalClocks = false;

    const auto reset = dx::configEffects(active, defaults);
    require(reset.history && reset.eraseHistory, "reset must stop saving history, after asking");
    require(reset.notifications, "reset must stop reading notifications");
    require(reset.display && reset.reserve && reset.hideTaskbar && reset.clocks, "reset left the old layout");

    const auto enable = dx::configEffects(defaults, active);
    require(enable.history && !enable.eraseHistory && enable.notifications, "import must start history and access");
    require(enable.display && enable.reserve && !enable.hideTaskbar && enable.clocks, "import left the old layout");

    dx::Config face;
    face.face = L"Meiryo UI";
    require(dx::configEffects(defaults, face).display, "a font change must rebuild fonts");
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
        else {
            checkConfig(argv[1]);
            checkStoredValues(argv[1]);
            checkSafeModeSave(argv[1]);
            checkEffects();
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
