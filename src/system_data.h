#pragma once
#include "common.h"
#include <audioclient.h>
#include <memory>
#include <pdh.h>

namespace dx {
struct AudioStream {
    std::wstring name, path;
    ComPtr<ISimpleAudioVolume> control;
    float volume{};
    bool muted{};
};
std::vector<AudioStream> audioStreams();
struct RadioStatus {
    std::wstring wifi=L"Windows で確認", bluetooth=L"Windows で確認", battery;
    int brightness{-1};
};
RadioStatus readRadioStatus();
int monitorBrightness(HMONITOR monitor, int requested = -1);
class SystemTelemetry {
public:
    ~SystemTelemetry();
    void update(bool visible);
    int gpu{-1};
    double received{},sent{};
    bool networkAvailable{};
private:
    PDH_HQUERY query_{};
    PDH_HCOUNTER engine_{};
    ULONGLONG time_{},read_{},written_{};
};
struct FileMatch { std::wstring name,path; };
struct FileQueryResult { std::vector<FileMatch> items; HRESULT status{}; };
FileQueryResult searchFiles(std::wstring text);
}
