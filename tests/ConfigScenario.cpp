#include "../src/services.h"

#include <cstdio>
#include <fstream>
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
}

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) {
        std::fputs("Usage: ConfigScenario <test-output-directory>\n", stderr);
        return 2;
    }
    try {
        winrt::init_apartment();
        checkConfig(argv[1]);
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
