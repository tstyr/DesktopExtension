#pragma once
#include "common.h"
#include <memory>
#include <deque>

namespace dx {
struct Config {
    bool notificationAccess{}, glass{true}, light{}, dockAlways{}, hideTaskbar{true}, saver{}, reserveTop{true};
    bool weatherBar{}, clockWidget{}, statsWidget{}, weatherWidget{}, widgetTransparent{};
    int widgetCorner{1}, widgetOpacity{94};
    bool showMetrics{true}, showMedia{true}, showNotifications{true}, reduceMotion{};
    std::wstring game, keepPlaying, video, image, city;
    std::vector<std::wstring> pins, gallery;
    std::vector<int> modules{1, 2, 3, 9, 4, 5, 6, 7, 8};
    static Config load(bool safe);
    bool save() const;
    bool exportTo(const fs::path& path) const;
    static bool importFrom(const fs::path& path, Config& config);
};
struct Notice {
    unsigned id{};
    long long time{};
    std::wstring app, title, body;
};
struct NowPlaying {
    std::wstring title, artist, app;
    bool playing{}, toggle{}, next{}, previous{}, seek{};
    long long position{}, length{}, start{};
    std::vector<BYTE> artwork;
};
struct ServiceSnapshot {
    NowPlaying media;
    std::vector<Notice> notices;
    std::deque<Notice> recent;
    bool identity{}, mediaReady{}, notificationEnabled{};
    int access{-1};
};
class Services {
public:
    explicit Services(HWND owner);
    ~Services();
    void start(bool notifications);
    void requestNotifications();
    void stopNotifications();
    void checkPermission();
    static int probeNotifications();
    void removeNotification(unsigned id);
    void transport(int command, long long value = 0);
    ServiceSnapshot snapshot() const;
    struct State;
private:
    std::shared_ptr<State> state_;
};
struct AppItem { std::wstring name, target; };
std::vector<AppItem> installedApps();
void launchTarget(const std::wstring& target);
HICON targetIcon(const std::wstring& target);
struct Metrics {
    int cpu{-1}, ram{-1};
    std::deque<int> history;
    void sample();
private:
    unsigned long long idle_{}, work_{};
};
}
