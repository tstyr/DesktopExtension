#pragma once
#include "core/common.h"
#include <memory>
#include <deque>
#include <optional>

namespace dx {
// Explorer and Notepad. Used for first run, reset and files without a pins key; a saved [] stays empty.
std::vector<std::wstring> defaultPins();
struct Config {
    bool notificationAccess{}, persistNotices{}, glass{true}, light{}, wallAccent{}, dockAlways{}, hideTaskbar{true}, saver{}, reserveTop{true};
    bool weatherBar{}, clockWidget{}, statsWidget{}, weatherWidget{}, widgetTransparent{};
    bool systemTheme{};
    int widgetCorner{1}, widgetOpacity{94}, uiScale{100}, corner{26}, spacing{10}, tint{}, surfaceOpacity{97};
    std::wstring face{L"Segoe UI"};
    bool showMetrics{true}, showMedia{true}, showNotifications{true}, reduceMotion{};
    bool showAdditionalClocks{true}, showTrayApps{true};
    std::wstring game, keepPlaying, video, image, city;
    std::vector<std::wstring> pins{defaultPins()}, gallery, favorites;
    std::vector<int> modules{1, 2, 3, 9, 4, 5, 6, 7, 8};
    static Config load(bool safe);
    // Reads settings.json or its backup from directory; load() logs the reported problem.
    static Config loadFrom(const fs::path& directory, std::wstring_view* problem = nullptr);
    bool save() const;
    bool exportTo(const fs::path& path) const;
    // userFile: a file picked by the user must contain at least one settings key.
    static bool importFrom(const fs::path& path, Config& config, bool userFile=false);
    // For safe mode, where load() does not read the file. stored() is the file, else its .bak.
    static Config stored(const fs::path& path);
    // exportTo(), but an unreadable file is first set aside as load() does, so that it does not become the .bak.
    bool replaceFile(const fs::path& path) const;
};
struct Notice {
    unsigned id{};
    long long time{};
    std::wstring app, title, body, source;
};
using NoticeKey=std::pair<unsigned,long long>; // id and creation time
struct NowPlaying {
    std::wstring title, artist, app;
    bool playing{}, toggle{}, next{}, previous{}, seek{};
    long long position{}, length{}, start{};
    long long minSeek{}, maxSeek{};
    ULONGLONG positionAt{};
    double rate{1.0};
    unsigned long long item{};
    std::optional<long long> pendingPosition;
    std::vector<BYTE> artwork;

    bool canSeek() const { return seek&&length>0&&maxSeek>minSeek; }
    long long positionNow(ULONGLONG now) const {
        const auto elapsed=playing&&positionAt&&now>positionAt?(now-positionAt)*10000.0*rate:0.0;
        return elapsed>=length-position?length:position+static_cast<long long>(elapsed);
    }
};
struct ServiceSnapshot {
    NowPlaying media;
    std::vector<std::wstring> mediaSources;
    std::vector<Notice> notices;
    size_t unread{};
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
    void removeFromHistory(const std::vector<NoticeKey>& keys);
    void persistHistory(bool enabled);
    void markRead();
    void selectMedia(const std::wstring& source);
    void transport(int command);
    void seekMedia(unsigned long long item, long long position);
    ServiceSnapshot snapshot() const;
    struct State;
private:
    std::shared_ptr<State> state_;
};
enum class AppKind { application,settings,file,folder };
struct AppItem {
    std::wstring name, target;
    AppKind kind{AppKind::application};
    std::wstring group;
};
std::vector<AppItem> startMenuApps(std::vector<AppItem> apps);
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
