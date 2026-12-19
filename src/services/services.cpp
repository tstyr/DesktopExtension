#include "services/services.h"
#include "core/storage.h"
#include "services/history.h"
#include <appmodel.h>
#include <fstream>
#include <mutex>
#include <sstream>
#include <propkey.h>
#include <shobjidl.h>
#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.UI.Notifications.h>
#include <winrt/Windows.UI.Notifications.Management.h>

namespace dx {
using namespace winrt;
using namespace winrt::Windows::Data::Json;
using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::UI::Notifications;
using namespace winrt::Windows::UI::Notifications::Management;
namespace {
JsonArray strings(const std::vector<std::wstring>& input) {
    JsonArray result;
    for (auto& value : input) result.Append(JsonValue::CreateStringValue(value));
    return result;
}
std::vector<std::wstring> readStrings(const JsonObject& json, const wchar_t* key, size_t max) {
    std::vector<std::wstring> result;
    if (!json.HasKey(key)) return result;
    for (auto value : json.GetNamedArray(key)) {
        auto text = value.GetString();
        if (!text.empty() && text.size() < 32768) result.emplace_back(text);
        if (result.size() == max) break;
    }
    return result;
}
Config interpret(const JsonObject& json) {
    const auto version = json.GetNamedNumber(L"schemaVersion", 0);
    if (version != 0 && version != 1) throw hresult_invalid_argument();
    Config c;
    c.persistNotices = json.GetNamedBoolean(L"persistNotices", c.persistNotices);
    c.notificationAccess = json.GetNamedBoolean(L"notificationAccess", c.notificationAccess);
    c.glass = json.GetNamedBoolean(L"glass", c.glass);
    c.light = json.GetNamedBoolean(L"light", c.light);
    c.systemTheme = json.GetNamedBoolean(L"systemTheme", c.systemTheme);
    c.wallAccent=json.GetNamedBoolean(L"wallAccent",false);
    c.dockAlways = json.GetNamedBoolean(L"dockAlways", c.dockAlways);
    c.hideTaskbar = json.GetNamedBoolean(L"hideTaskbar", c.hideTaskbar);
    c.saver = json.GetNamedBoolean(L"powerSaver", c.saver);
    c.reserveTop = json.GetNamedBoolean(L"reserveTop", c.reserveTop);
    c.reduceMotion = json.GetNamedBoolean(L"reduceMotion", c.reduceMotion);
    c.weatherBar = json.GetNamedBoolean(L"weatherBar", c.weatherBar);
    c.clockWidget = json.GetNamedBoolean(L"clockWidget", c.clockWidget);
    c.statsWidget = json.GetNamedBoolean(L"statsWidget", c.statsWidget);
    c.weatherWidget = json.GetNamedBoolean(L"weatherWidget", c.weatherWidget);
    c.widgetTransparent = json.GetNamedBoolean(L"widgetTransparent", c.widgetTransparent);
    c.uiScale=static_cast<int>(std::clamp(json.GetNamedNumber(L"uiScale",c.uiScale),80.0,130.0));
    c.corner=static_cast<int>(std::clamp(json.GetNamedNumber(L"corner",c.corner),16.0,32.0));
    c.spacing=static_cast<int>(std::clamp(json.GetNamedNumber(L"spacing",c.spacing),6.0,16.0));
    c.tint=static_cast<int>(std::clamp(json.GetNamedNumber(L"tint",c.tint),0.0,3.0));
    c.surfaceOpacity=static_cast<int>(std::clamp(json.GetNamedNumber(L"surfaceOpacity",c.surfaceOpacity),75.0,100.0));
    c.face=std::wstring(json.GetNamedString(L"face",c.face)).substr(0,LF_FACESIZE-1);
    c.widgetCorner = static_cast<int>(std::clamp(json.GetNamedNumber(L"widgetCorner", c.widgetCorner), 0.0, 3.0));
    c.widgetOpacity = static_cast<int>(std::clamp(json.GetNamedNumber(L"widgetOpacity", c.widgetOpacity), 35.0, 100.0));
    c.showMetrics = json.GetNamedBoolean(L"showMetrics", c.showMetrics);
    c.showMedia = json.GetNamedBoolean(L"showMedia", c.showMedia);
    c.showNotifications = json.GetNamedBoolean(L"showNotifications", c.showNotifications);
    c.showAdditionalClocks = json.GetNamedBoolean(L"showAdditionalClocks", c.showAdditionalClocks);
    c.showTrayApps = json.GetNamedBoolean(L"showTrayApps", c.showTrayApps);
    c.game = json.GetNamedString(L"pauseExecutable", L"");
    c.keepPlaying = json.GetNamedString(L"continueExecutable", L"");
    c.video = json.GetNamedString(L"video", L"");
    c.image = json.GetNamedString(L"image", L"");
    c.city = json.GetNamedString(L"city", L"");
    c.gallery = readStrings(json, L"gallery", 80);
    c.favorites = readStrings(json,L"favorites",80);
    if (json.HasKey(L"pins")) c.pins = readStrings(json, L"pins", 24);
    if (json.HasKey(L"modules")) {
        c.modules.clear();
        for (auto value : json.GetNamedArray(L"modules")) {
            double num = value.GetNumber();
            if (num < 1 || num > 9 || std::floor(num) != num) continue;
            int item = static_cast<int>(num);
            if (std::find(c.modules.begin(), c.modules.end(), item) == c.modules.end()) c.modules.push_back(item);
        }
    }
    return c;
}
std::string serialize(const Config& c) {
    JsonObject json;
    auto flag = [&](const wchar_t* key, bool setting) { json.SetNamedValue(key, JsonValue::CreateBooleanValue(setting)); };
    auto text = [&](const wchar_t* key, const std::wstring& setting) { json.SetNamedValue(key, JsonValue::CreateStringValue(setting)); };
    json.SetNamedValue(L"schemaVersion", JsonValue::CreateNumberValue(1));
    flag(L"notificationAccess", c.notificationAccess);flag(L"persistNotices", c.persistNotices);
    flag(L"glass", c.glass); flag(L"light", c.light);flag(L"wallAccent",c.wallAccent); flag(L"dockAlways", c.dockAlways);
    flag(L"systemTheme", c.systemTheme);
    flag(L"hideTaskbar", c.hideTaskbar); flag(L"powerSaver", c.saver); flag(L"reserveTop", c.reserveTop);
    flag(L"weatherBar", c.weatherBar); flag(L"clockWidget", c.clockWidget);
    flag(L"statsWidget", c.statsWidget); flag(L"weatherWidget", c.weatherWidget);
    flag(L"widgetTransparent", c.widgetTransparent);
    json.SetNamedValue(L"uiScale",JsonValue::CreateNumberValue(c.uiScale));
    json.SetNamedValue(L"corner",JsonValue::CreateNumberValue(c.corner));
    json.SetNamedValue(L"spacing",JsonValue::CreateNumberValue(c.spacing));
    json.SetNamedValue(L"surfaceOpacity",JsonValue::CreateNumberValue(c.surfaceOpacity));
    json.SetNamedValue(L"tint",JsonValue::CreateNumberValue(c.tint));
    text(L"face",c.face);
    json.SetNamedValue(L"widgetCorner", JsonValue::CreateNumberValue(c.widgetCorner));
    json.SetNamedValue(L"widgetOpacity", JsonValue::CreateNumberValue(c.widgetOpacity));
    flag(L"reduceMotion", c.reduceMotion); flag(L"showMetrics", c.showMetrics); flag(L"showMedia", c.showMedia);
    flag(L"showNotifications", c.showNotifications);
    flag(L"showAdditionalClocks", c.showAdditionalClocks); flag(L"showTrayApps", c.showTrayApps);
    text(L"pauseExecutable", c.game); text(L"continueExecutable", c.keepPlaying);
    text(L"video", c.video); text(L"image", c.image); text(L"city", c.city);
    json.SetNamedValue(L"gallery", strings(c.gallery));
    json.SetNamedValue(L"favorites",strings(c.favorites)); json.SetNamedValue(L"pins", strings(c.pins));
    JsonArray modules;
    for (auto item : c.modules) modules.Append(JsonValue::CreateNumberValue(item));
    json.SetNamedValue(L"modules", modules);
    return to_string(json.Stringify()) + "\n";
}
bool packageIdentity() {
    UINT32 size{};
    return GetCurrentPackageFullName(&size, nullptr) == ERROR_INSUFFICIENT_BUFFER;
}
bool hasSettingsKey(const JsonObject& json) {
    const auto known = JsonObject::Parse(to_hstring(serialize(Config{})));
    for (const auto& member : json)
        if (known.HasKey(member.Key())) return true;
    return false;
}
// Preserve the unreadable file without replacing the valid backup.
bool moveAside(const fs::path& path) {
    auto damaged = path; damaged += L".invalid-" + std::to_wstring(ticks());
    return MoveFileExW(path.c_str(), damaged.c_str(), MOVEFILE_WRITE_THROUGH) != FALSE;
}
}
std::vector<std::wstring> defaultPins() {
    wchar_t windows[MAX_PATH]{};
    if (!GetWindowsDirectoryW(windows, MAX_PATH)) return {};
    return {(fs::path(windows) / L"explorer.exe").wstring(), (fs::path(windows) / L"system32" / L"notepad.exe").wstring()};
}
bool Config::importFrom(const fs::path& path, Config& config, bool userFile) {
    std::error_code error;
    const auto size = fs::file_size(path, error);
    if (error || size == 0 || size > 4 * 1024 * 1024) return false;
    try {
        std::ifstream stream(path, std::ios::binary);
        if (!stream) return false;
        std::string value(static_cast<size_t>(size), '\0');
        if (!stream.read(value.data(), static_cast<std::streamsize>(size))) return false;
        if (value.starts_with("\xEF\xBB\xBF")) value.erase(0, 3);
        const auto json = JsonObject::Parse(to_hstring(value));
        if (userFile && !hasSettingsKey(json)) return false;
        config = interpret(json);
        return true;
    } catch (...) { return false; }
}
Config Config::load(bool safe) {
    if (safe || dataPath().empty()) {
        Config config;
        config.hideTaskbar = false; config.reserveTop = false; config.glass = false;
        return config;
    }
    std::wstring_view problem;
    auto config = loadFrom(dataPath(), &problem);
    if (!problem.empty()) log(problem);
    return config;
}
Config Config::loadFrom(const fs::path& directory, std::wstring_view* problem) {
    Config config;
    auto path = directory / L"settings.json";
    auto backup = path; backup += L".bak";
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        // An interrupted replace can leave only the backup; the next save keeps it.
        if (importFrom(backup, config)) {
            if (problem) *problem = L"Configuration missing; loaded backup";
        } else if (GetFileAttributesW(backup.c_str()) != INVALID_FILE_ATTRIBUTES) {
            if (problem) *problem = L"Configuration missing; backup unreadable";
            config.hideTaskbar = false; config.reserveTop = false;
        }
    } else if (!importFrom(path, config)) {
        if (problem) *problem = L"Invalid configuration; attempting backup";
        if (!importFrom(backup, config)) {
            config.hideTaskbar = false; config.reserveTop = false;
        }
        if (moveAside(path)) config.exportTo(path);
    }
    return config;
}
Config Config::stored(const fs::path& path) {
    Config config;
    auto backup = path; backup += L".bak";
    if (!importFrom(path, config)) importFrom(backup, config);
    return config;
}
bool Config::replaceFile(const fs::path& path) const {
    if (path.parent_path().empty()) return false;
    Config current;
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES && !importFrom(path, current) && !moveAside(path))
        return false;
    return exportTo(path);
}
bool Config::save() const { return !dataPath().empty() && exportTo(dataPath() / L"settings.json"); }
bool Config::exportTo(const fs::path& path) const {
    try { return atomicWrite(path, serialize(*this), true); } catch (...) { return false; }
}

struct SeekRequest {
    unsigned long long item;
    long long position;
};
struct Services::State {
    explicit State(HWND target) : owner(target) { values.identity = packageIdentity(); }
    mutable std::mutex lock;
    HWND owner{};
    ServiceSnapshot values;
    GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
    GlobalSystemMediaTransportControlsSession session{nullptr};
    event_token current{}, sessions{}, media{}, playback{}, timeline{}, notification{};
    std::wstring selectedMedia;
    long long reportedPosition{}, timelineUpdated{};
    std::optional<SeekRequest> queuedSeek;
    bool seeking{};
    NoticeHistory history;
    bool persist{};
    UserNotificationListener listener{nullptr};
    unsigned long long mediaGeneration{}, noticeGeneration{};
    ULONGLONG pollAfter{};
    bool synced{}, syncing{}, noticeDirty{}, accessRunning{};
    void changed(WPARAM reason) const { if (owner) PostMessageW(owner, WM_SERVICE, reason, 0); }
};
namespace {
using S = Services::State;
void readPlayback(S& state) {
    auto& media = state.values.media;
    const auto now = ticks();
    const auto previousPosition = media.positionNow(now);
    const bool wasPlaying = media.playing;
    const auto oldRate = media.rate;
    media.playing = media.toggle = media.next = media.previous = media.seek = false;
    media.rate = 1.0;
    try {
        if (const auto info = state.session.GetPlaybackInfo()) {
            media.playing = info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
            if (const auto rate = info.PlaybackRate(); rate && std::isfinite(rate.Value()) && rate.Value() > 0)
                media.rate = rate.Value();
            if (const auto controls = info.Controls()) {
                media.toggle = controls.IsPlayPauseToggleEnabled() || controls.IsPlayEnabled() || controls.IsPauseEnabled();
                media.next = controls.IsNextEnabled();
                media.previous = controls.IsPreviousEnabled();
                media.seek = controls.IsPlaybackPositionEnabled();
            }
        }
    } catch (...) {}

    try {
        if (const auto time = state.session.GetTimelineProperties()) {
            const auto start = time.StartTime().count();
            const auto end = std::max(start, time.EndTime().count());
            const auto reported = std::clamp(time.Position().count(), start, end) - start;
            const auto updated = time.LastUpdatedTime().time_since_epoch().count();
            const bool newSample = !media.positionAt || state.reportedPosition != reported ||
                state.timelineUpdated != updated || media.start != start || media.length != end - start;
            media.start = start;
            media.length = end - start;
            state.reportedPosition = reported;
            state.timelineUpdated = updated;
            const auto minSeek = time.MinSeekTime().count();
            const auto maxSeek = time.MaxSeekTime().count();
            // Some players omit both bounds while advertising position control.
            media.minSeek = std::clamp(minSeek || maxSeek ? minSeek : start, start, end) - start;
            media.maxSeek = std::clamp(minSeek || maxSeek ? maxSeek : end, start, end) - start;
            if (newSample) {
                const auto utcNow = winrt::clock::now().time_since_epoch().count();
                const auto elapsed = media.playing && updated > 0 && utcNow > updated ? (utcNow - updated) * media.rate : 0.0;
                media.position = elapsed >= media.length - reported ? media.length : reported + static_cast<long long>(elapsed);
                media.positionAt = now;
            } else if (wasPlaying != media.playing || oldRate != media.rate) {
                media.position = previousPosition;
                media.positionAt = now;
            }
            return;
        }
    } catch (...) {}
    media.start = media.length = media.position = media.minSeek = media.maxSeek = 0;
    media.positionAt = 0;
}
void refreshPlayback(const std::shared_ptr<S>& state, const GlobalSystemMediaTransportControlsSession& session) {
    std::lock_guard guard(state->lock);
    if (!state->owner || state->session != session) return;
    readPlayback(*state);
    state->changed(1);
}
fire_and_forget readMediaDetails(std::shared_ptr<S> state, GlobalSystemMediaTransportControlsSession session,
                                std::optional<unsigned long long> initialItem = std::nullopt) {
    unsigned long long generation{};
    {
        std::lock_guard guard(state->lock);
        if (!state->owner || state->session != session) co_return;
        auto& media = state->values.media;
        if (initialItem && *initialItem != media.item) co_return;
        if (!initialItem) {
            media.item = ++state->mediaGeneration;
            media.pendingPosition.reset();
            media.positionAt = 0;
            readPlayback(*state);
            state->changed(1);
        }
        generation = media.item;
    }
    NowPlaying result;
    try {
        if (const auto properties = co_await session.TryGetMediaPropertiesAsync()) {
            result.title = properties.Title(); result.artist = properties.Artist();
            auto thumbnail = properties.Thumbnail();
            if (thumbnail) {
                try {
                    auto image = co_await thumbnail.OpenReadAsync();
                    if (image.Size() <= 4 * 1024 * 1024) {
                        winrt::Windows::Storage::Streams::DataReader reader(image);
                        const auto loaded = co_await reader.LoadAsync(static_cast<uint32_t>(image.Size()));
                        result.artwork.resize(loaded);
                        reader.ReadBytes(result.artwork);
                    }
                } catch (...) {}
            }
        }
    } catch (...) {}
    std::lock_guard guard(state->lock);
    if (generation == state->mediaGeneration && state->owner) {
        auto& media = state->values.media;
        media.title = std::move(result.title);
        media.artist = std::move(result.artist);
        media.artwork = std::move(result.artwork);
        state->changed(1);
    }
}
void unbind(S& state) {
    if (!state.session) return;
    try {
        state.session.MediaPropertiesChanged(state.media);
        state.session.PlaybackInfoChanged(state.playback);
        state.session.TimelinePropertiesChanged(state.timeline);
    } catch (...) {}
    state.session = nullptr;
}
void refreshSession(const std::shared_ptr<S>& state) {
    GlobalSystemMediaTransportControlsSession session{nullptr};
    unsigned long long item{};
    try {
        std::lock_guard guard(state->lock);
        if (!state->manager || !state->owner) return;
        state->values.mediaSources.clear();
        for(auto candidate:state->manager.GetSessions()){
            const std::wstring app(candidate.SourceAppUserModelId());
            if(std::find(state->values.mediaSources.begin(),state->values.mediaSources.end(),app)==state->values.mediaSources.end())
                state->values.mediaSources.push_back(app);
            if(!state->selectedMedia.empty()&&app==state->selectedMedia)session=candidate;
        }
        if (!session) session = state->manager.GetCurrentSession();
        if (session == state->session) {
            state->changed(1);
            return;
        }
        unbind(*state);
        state->session = session;
        state->values.media = {};
        state->values.media.item = item = ++state->mediaGeneration;
        if (session) {
            state->values.media.app = session.SourceAppUserModelId();
            readPlayback(*state);
        }
        state->changed(1);
        if (session) {
            std::weak_ptr<S> weak = state;
            state->media = session.MediaPropertiesChanged([weak](const auto& sender, const auto&) {
                if (auto active = weak.lock()) readMediaDetails(active, sender);
            });
            auto refresh = [weak](const auto& sender, const auto&) {
                if (auto active = weak.lock()) refreshPlayback(active, sender);
            };
            state->playback = session.PlaybackInfoChanged(refresh);
            state->timeline = session.TimelinePropertiesChanged(refresh);
        }
    } catch (...) {}
    if (session) readMediaDetails(state, session, item);
}
fire_and_forget initMedia(std::shared_ptr<S> state) {
    try {
        auto manager = co_await GlobalSystemMediaTransportControlsSessionManager::RequestAsync();
        {
            std::lock_guard guard(state->lock);
            if (!state->owner) co_return;
            state->manager = manager;
            std::weak_ptr<S> weak = state;
            state->current = manager.CurrentSessionChanged([weak](auto&&, auto&&) {
                if (auto active = weak.lock()) refreshSession(active);
            });
            state->sessions = manager.SessionsChanged([weak](auto&&, auto&&) {
                if(auto active=weak.lock())refreshSession(active);
            });
            state->values.mediaReady = true;
        }
        log(L"GSMTC session manager available");
        refreshSession(state);
    } catch (const hresult_error& e) { log(L"GSMTC unavailable " + errorHex(e.code())); }
}
fire_and_forget syncNotices(std::shared_ptr<S> state) {
    UserNotificationListener listener = nullptr;
    unsigned long long generation{};
    {
        std::lock_guard guard(state->lock);
        if (!state->owner || !state->listener || !state->values.notificationEnabled) co_return;
        if (state->syncing) { state->noticeDirty = true; co_return; }
        state->syncing = true; listener = state->listener; generation = state->noticeGeneration;
    }
    auto access = UserNotificationListenerAccessStatus::Unspecified;
    std::vector<Notice> list;
    bool success = false;
    try {
        access = listener.GetAccessStatus();
        if (access == UserNotificationListenerAccessStatus::Allowed) {
            auto snapshot = co_await listener.GetNotificationsAsync(NotificationKinds::Toast);
            for (const auto& notification : snapshot) {
                try {
                    auto binding = notification.Notification().Visual().GetBinding(KnownNotificationBindings::ToastGeneric());
                    if (!binding) continue;
                    auto words = binding.GetTextElements();
                    Notice notice{notification.Id(), notification.CreationTime().time_since_epoch().count(),
                        std::wstring(notification.AppInfo().DisplayInfo().DisplayName()), {}, {}, {}};
                    try { notice.source=notification.AppInfo().AppUserModelId(); } catch(...) {}
                    for (uint32_t i = 0; i < words.Size(); ++i) {
                        auto text = words.GetAt(i).Text();
                        if (!i) notice.title = text;
                        else { if (!notice.body.empty()) notice.body += L" "; notice.body += text; }
                    }
                    notice.title.resize(std::min<size_t>(notice.title.size(),256));
                    notice.body.resize(std::min<size_t>(notice.body.size(),2048));
                    list.push_back(std::move(notice));
                } catch (...) {}
            }
            std::sort(list.begin(), list.end(), [](const Notice& a, const Notice& b) { return a.time > b.time; });
            if (list.size() > 500) list.resize(500);
            access = listener.GetAccessStatus();
            success = access == UserNotificationListenerAccessStatus::Allowed;
        }
    } catch (const hresult_error& e) { log(L"Notification sync error " + errorHex(e.code())); }
    bool retry = false;
    {
        std::lock_guard guard(state->lock);
        state->syncing = false;
        retry = std::exchange(state->noticeDirty, false);
        if (generation == state->noticeGeneration && state->owner) {
            if (success) {
                bool kept=false;
                size_t arrival=0;
                for(const auto& notice:list) {
                    auto exists=[&](const Notice& item){return item.id==notice.id&&item.time==notice.time;};
                    if(state->synced&&std::none_of(state->values.notices.begin(),state->values.notices.end(),exists))++arrival;
                    if(state->history.accept(notice)&&std::none_of(state->history.entries.begin(),state->history.entries.end(),exists)){
                        state->history.entries.push_back(notice);kept=true;
                    }
                }
                std::sort(state->history.entries.begin(),state->history.entries.end(),[](auto& a,auto& b){return a.time>b.time;});
                state->history.prune(); state->values.recent=state->history.entries;
                if(kept&&state->persist&&!state->history.save())log(L"Notification history save failed");
                const bool changed=!state->synced||arrival||list.size()!=state->values.notices.size();
                state->synced=true;state->values.notices=std::move(list);
                state->values.unread=std::min<size_t>(500,state->values.unread+arrival);
                if(changed){
                    log(L"Notification OS sync allowed; count="+std::to_wstring(state->values.notices.size()));
                    state->changed(arrival?3:2);
                }
            } else {
                state->synced = false;
                state->values.notices.clear(); state->values.recent.clear();
                state->changed(2);
            }
            state->values.access = success ? static_cast<int>(access) :
                (access == UserNotificationListenerAccessStatus::Allowed ? -2 : static_cast<int>(access));
        }
    }
    if (retry) syncNotices(state);
}
void bindNotices(const std::shared_ptr<S>& state) {
    {
        std::lock_guard guard(state->lock);
        if (!state->listener || state->notification.value || !state->values.notificationEnabled) return;
        if (state->values.identity) {
            std::weak_ptr<S> weak = state;
            try {
                state->notification = state->listener.NotificationChanged([weak](auto&&, auto&&) {
                    if (auto active = weak.lock()) syncNotices(active);
                });
            } catch (const hresult_error& e) { log(L"Notification event subscription " + errorHex(e.code())); }
        } else {
            log(L"Portable notification polling enabled");
        }
    }
    syncNotices(state);
}
fire_and_forget requestAccess(std::shared_ptr<S> state) {
    try {
        auto listener = UserNotificationListener::Current();
        const auto access = co_await listener.RequestAccessAsync();
        {
            std::lock_guard guard(state->lock);
            if (!state->owner || !state->values.notificationEnabled) co_return;
            state->accessRunning = false;
            state->listener = listener;
            state->values.access = static_cast<int>(access);
            ++state->noticeGeneration;
            state->changed(2);
        }
        log(L"Notification access status=" + std::to_wstring(static_cast<int>(access)));
        if (access == UserNotificationListenerAccessStatus::Allowed) bindNotices(state);
        syncNotices(state);
    } catch (const hresult_error& e) {
        std::lock_guard guard(state->lock);
        state->accessRunning = false;
        state->values.access = -2; state->changed(2);
        log(L"Notification access request " + errorHex(e.code()));
    }
}
fire_and_forget transportAction(std::shared_ptr<S> state, int command) {
    GlobalSystemMediaTransportControlsSession session = nullptr;
    {
        std::lock_guard guard(state->lock);
        session = state->session;
    }
    if (!session) co_return;
    bool success = false;
    try {
        if (command == 1) {
            auto info = session.GetPlaybackInfo();
            if (info.Controls().IsPlayPauseToggleEnabled()) success = co_await session.TryTogglePlayPauseAsync();
            else if (info.PlaybackStatus() == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing)
                success = co_await session.TryPauseAsync();
            else success = co_await session.TryPlayAsync();
        }
        if (command == 2) success = co_await session.TrySkipPreviousAsync();
        if (command == 3) success = co_await session.TrySkipNextAsync();
    } catch (...) {}
    if (!success) log(L"GSMTC command failed");
}
fire_and_forget sendSeeks(std::shared_ptr<S> state) {
    for (;;) {
        GlobalSystemMediaTransportControlsSession session{nullptr};
        SeekRequest request{};
        long long target{};
        {
            std::lock_guard guard(state->lock);
            if (!state->owner || !state->queuedSeek) {
                state->seeking = false;
                co_return;
            }
            request = *std::exchange(state->queuedSeek, std::nullopt);
            const auto& media = state->values.media;
            if (media.item == request.item && media.canSeek()) {
                session = state->session;
                target = media.start + std::clamp(request.position, media.minSeek, media.maxSeek);
            }
        }
        if (session) {
            bool success = false;
            try { success = co_await session.TryChangePlaybackPositionAsync(target); } catch (...) {}
            if (!success) log(L"GSMTC seek failed");
        }
        std::lock_guard guard(state->lock);
        auto& media = state->values.media;
        if (state->owner && media.item == request.item) {
            if (session) readPlayback(*state);
            if (!state->queuedSeek) media.pendingPosition.reset();
            state->changed(1);
        }
    }
}
}
Services::Services(HWND owner) : state_(std::make_shared<State>(owner)) {}
Services::~Services() {
    std::lock_guard guard(state_->lock);
    state_->owner = nullptr;
    try {
        if(state_->manager){state_->manager.CurrentSessionChanged(state_->current);state_->manager.SessionsChanged(state_->sessions);}
        if (state_->listener && state_->notification.value) state_->listener.NotificationChanged(state_->notification);
    } catch (...) {}
    unbind(*state_);
}
void Services::start(bool notifications) {
    initMedia(state_);
    log(state_->values.identity ? L"Package identity present" : L"No package identity");
    if (!notifications) return;
    try {
        auto listener = UserNotificationListener::Current();
        const auto access = listener.GetAccessStatus();
        {
            std::lock_guard lock(state_->lock);
            state_->listener = listener;
            state_->values.notificationEnabled = true;
            state_->values.access = static_cast<int>(access);
        }
        log(L"Notification access on startup=" + std::to_wstring(static_cast<int>(access)));
        if (access == UserNotificationListenerAccessStatus::Allowed) bindNotices(state_);
    } catch (const hresult_error& e) {
        std::lock_guard lock(state_->lock);
        state_->values.notificationEnabled = true;
        state_->values.access = -2;
        state_->changed(2);
        log(L"Notification startup probe " + errorHex(e.code()));
    }
}
void Services::requestNotifications() {
    {
        std::lock_guard guard(state_->lock);
        if (state_->accessRunning) return;
        state_->accessRunning = true;
        state_->values.notificationEnabled = true;
    }
    try {
        auto listener = UserNotificationListener::Current();
        const auto access = listener.GetAccessStatus();
        if (access == UserNotificationListenerAccessStatus::Allowed || !state_->values.identity) {
            {
                std::lock_guard lock(state_->lock);
                state_->listener = listener;
                state_->accessRunning = false;
                state_->values.access = static_cast<int>(access);
                state_->changed(2);
            }
            if (access == UserNotificationListenerAccessStatus::Allowed) bindNotices(state_);
            return;
        }
        requestAccess(state_);
    } catch (const hresult_error& e) {
        std::lock_guard lock(state_->lock);
        state_->accessRunning = false; state_->values.access = -2; state_->changed(2);
        log(L"Notification connection failed " + errorHex(e.code()));
    }
}
void Services::stopNotifications() {
    UserNotificationListener listener{nullptr}; event_token event{};
    {
        std::lock_guard lock(state_->lock);
        listener = state_->listener;
        event = std::exchange(state_->notification, {});
        state_->listener = nullptr;
        state_->values.notificationEnabled = false; state_->values.access = -1;
        state_->values.notices.clear(); state_->values.recent.clear();
        state_->synced = false; state_->accessRunning = false; state_->pollAfter = 0; ++state_->noticeGeneration;
        state_->changed(2);
    }
    try { if (listener && event.value) listener.NotificationChanged(event); } catch (...) {}
}
void Services::checkPermission() {
    bool refresh = false;
    {
        std::lock_guard lock(state_->lock);
        try {
            if (!state_->listener || !state_->values.notificationEnabled) return;
            const auto access = static_cast<int>(state_->listener.GetAccessStatus());
            const auto now = ticks();
            const bool polling = !state_->notification.value && now >= state_->pollAfter &&
                access == static_cast<int>(UserNotificationListenerAccessStatus::Allowed);
            if (polling) state_->pollAfter = now + 12000;
            refresh = !state_->syncing && (state_->values.access != access || polling);
        } catch (...) {}
    }
    if (refresh) syncNotices(state_);
}
int Services::probeNotifications() {
    try {
        auto listener = UserNotificationListener::Current();
        auto access = listener.GetAccessStatus();
        log(L"Notification isolated probe access=" + std::to_wstring(static_cast<int>(access)));
        if (access != UserNotificationListenerAccessStatus::Allowed) return 5;
        // This standalone command uses an MTA and logs aggregate counts only.
        auto result = listener.GetNotificationsAsync(NotificationKinds::Toast).get();
        unsigned withText = 0;
        for (const auto& item : result) {
            auto binding = item.Notification().Visual().GetBinding(KnownNotificationBindings::ToastGeneric());
            if (binding && binding.GetTextElements().Size()) ++withText;
        }
        log(L"Notification isolated OS probe returned " + std::to_wstring(result.Size()) +
            L" notification(s), text present in " + std::to_wstring(withText));
        return result.Size() ? 0 : 6;
    } catch (const hresult_error& e) {
        log(L"Notification isolated OS probe failed " + errorHex(e.code()));
        return 7;
    }
}
void Services::removeNotification(unsigned id) {
    try {
        UserNotificationListener listener{nullptr};
        { std::lock_guard guard(state_->lock); listener = state_->listener; }
        if (listener && listener.GetAccessStatus() == UserNotificationListenerAccessStatus::Allowed)
            listener.RemoveNotification(id);
        syncNotices(state_);
    } catch (const hresult_error& e) { log(L"Remove notification failed " + errorHex(e.code())); }
}
void Services::persistHistory(bool enabled) {
    std::lock_guard lock(state_->lock);
    if(state_->persist==enabled)return;
    state_->persist=enabled;
    if(enabled){
        if(!state_->history.entries.empty())state_->history.save();
        else if(!state_->history.load()&&state_->history.unreadable)log(L"Notification history could not be read");
        if(state_->values.access==1)state_->values.recent=state_->history.entries;
    }else NoticeHistory::eraseFile();
}
// One call per user action: saving encrypts and flushes the whole file on the caller's thread.
void Services::removeFromHistory(const std::vector<NoticeKey>& keys) {
    std::lock_guard lock(state_->lock);
    state_->history.remove(keys); state_->values.recent=state_->history.entries;
    if(state_->persist&&!state_->history.save())log(L"Notification history save failed");
    state_->changed(2);
}
void Services::markRead() {
    std::lock_guard lock(state_->lock); state_->values.unread=0; state_->changed(5);
}
void Services::selectMedia(const std::wstring& source) {
    {std::lock_guard lock(state_->lock);state_->selectedMedia=source;}
    refreshSession(state_);
}
void Services::transport(int command) { transportAction(state_, command); }
void Services::seekMedia(unsigned long long item, long long position) {
    {
        std::lock_guard guard(state_->lock);
        auto& media = state_->values.media;
        if (!state_->owner || !state_->session || media.item != item || !media.canSeek()) return;
        position = std::clamp(position, media.minSeek, media.maxSeek);
        state_->queuedSeek = SeekRequest{item, position};
        media.pendingPosition = position;
        state_->changed(1);
        if (std::exchange(state_->seeking, true)) return;
    }
    sendSeeks(state_);
}
ServiceSnapshot Services::snapshot() const { std::lock_guard guard(state_->lock); return state_->values; }

std::vector<AppItem> installedApps() {
    ComPtr<IShellItem> folder;
    std::vector<AppItem> result;
    if (FAILED(SHCreateItemFromParsingName(L"shell:AppsFolder", nullptr, IID_PPV_ARGS(&folder)))) return result;
    ComPtr<IEnumShellItems> entries;
    if (FAILED(folder->BindToHandler(nullptr, BHID_EnumItems, IID_PPV_ARGS(&entries)))) return result;
    for (;;) {
        ComPtr<IShellItem> item;
        if (entries->Next(1, &item, nullptr) != S_OK) break;
        PWSTR title{}, id{};
        if (SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &title)) &&
            SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &id)) && *id) {
            std::wstring target = id;
            if (!target.starts_with(L"shell:") && !target.starts_with(L"::") && !fs::path(target).is_absolute())
                target = L"shell:AppsFolder\\" + target;
            result.push_back({title, std::move(target)});
        }
        CoTaskMemFree(title); CoTaskMemFree(id);
        if (result.size() == 2048) break;
    }
    std::sort(result.begin(), result.end(), [](const AppItem& left, const AppItem& right) {
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE, left.name.c_str(), -1,
            right.name.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
    });
    return result;
}
namespace {
struct StartMenuShortcut {
    AppItem item;
    std::wstring appId;
};
void collectStartMenu(const fs::path& directory,const fs::path& group,std::vector<StartMenuShortcut>& shortcuts,
    std::vector<AppItem>& folders) {
    std::error_code error;
    fs::directory_iterator entry(directory,fs::directory_options::skip_permission_denied,error),end;
    for(;!error&&entry!=end;entry.increment(error)){
        const auto path=entry->path();
        const auto attributes=GetFileAttributesW(path.c_str());
        if(attributes==INVALID_FILE_ATTRIBUTES||(attributes&FILE_ATTRIBUTE_HIDDEN))continue;
        const bool folder=(attributes&FILE_ATTRIBUTE_DIRECTORY)!=0;
        if(folder&&(attributes&FILE_ATTRIBUTE_REPARSE_POINT))continue;
        const auto extension=path.extension().wstring();
        if(!folder&&!equal(extension,L".lnk")&&!equal(extension,L".url")&&!equal(extension,L".appref-ms"))continue;

        const auto relative=group/path.filename();
        const auto target=folder?relative.wstring():path.wstring();
        const auto parent=group.wstring();
        std::wstring title=folder?path.filename().wstring():path.stem().wstring();
        std::wstring appId;
        ComPtr<IShellItem2> item;
        if(SUCCEEDED(SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(&item)))){
            PWSTR value{};
            if(SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY,&value))&&value)title=value;
            CoTaskMemFree(value);
            value=nullptr;
            if(!folder&&SUCCEEDED(item->GetString(PKEY_AppUserModel_ID,&value))&&value&&*value)
                appId=L"shell:AppsFolder\\"+std::wstring(value);
            CoTaskMemFree(value);
        }
        if(folder){
            collectStartMenu(path,relative,shortcuts,folders);
            const auto duplicate=std::any_of(folders.begin(),folders.end(),[&](const AppItem& prior){
                return equal(prior.target,target);
            });
            if(!duplicate)folders.push_back({std::move(title),target,AppKind::folder,parent});
        }else{
            shortcuts.push_back({{std::move(title),target,AppKind::application,parent},std::move(appId)});
        }
    }
}
void appendStartMenuFolders(std::vector<AppItem>& items,std::vector<AppItem>& folders) {
    const auto containsGroup=[](std::wstring_view folder,std::wstring_view group){
        return group.size()>=folder.size()&&equal(group.substr(0,folder.size()),folder)&&
            (group.size()==folder.size()||group[folder.size()]==L'\\');
    };
    // Count surviving apps before moving any of them out of their original folders.
    std::erase_if(folders,[&](const AppItem& folder){
        return std::count_if(items.begin(),items.end(),[&](const AppItem& item){
            return containsGroup(folder.target,item.group);
        })<2;
    });
    for(auto& item:items){
        std::wstring_view parent;
        for(const auto& folder:folders){
            if(folder.target.size()>parent.size()&&containsGroup(folder.target,item.group))parent=folder.target;
        }
        item.group=parent;
    }
    for(auto& folder:folders)items.push_back(std::move(folder));
}
}
std::vector<AppItem> startMenuApps(std::vector<AppItem> apps) {
    std::vector<StartMenuShortcut> shortcuts;
    std::vector<AppItem> folders;
    for(const auto* location:{&FOLDERID_Programs,&FOLDERID_CommonPrograms}){
        PWSTR directory{};
        if(SUCCEEDED(SHGetKnownFolderPath(*location,KF_FLAG_DEFAULT,nullptr,&directory))&&directory)
            collectStartMenu(directory,{},shortcuts,folders);
        CoTaskMemFree(directory);
    }
    std::stable_partition(shortcuts.begin(),shortcuts.end(),[](const StartMenuShortcut& shortcut){
        return shortcut.item.group.empty();
    });
    std::vector<AppItem> items;
    std::vector<std::wstring_view> chosenIds;
    for(const auto& shortcut:shortcuts){
        const bool hasId=!shortcut.appId.empty()&&std::any_of(chosenIds.begin(),chosenIds.end(),
            [&](std::wstring_view id){return equal(id,shortcut.appId);});
        const bool hasName=std::any_of(items.begin(),items.end(),[&](const AppItem& item){
            return equal(item.name,shortcut.item.name);
        });
        if(!hasId&&!hasName){
            items.push_back(shortcut.item);
            if(!shortcut.appId.empty())chosenIds.push_back(shortcut.appId);
        }
    }
    appendStartMenuFolders(items,folders);
    const auto menuCount=items.size();
    for(auto& app:apps){
        // Check all shortcuts so that a discarded copy cannot return through AppsFolder.
        const bool hasShortcut=std::any_of(shortcuts.begin(),shortcuts.end(),[&](const StartMenuShortcut& shortcut){
            return equal(shortcut.appId,app.target)||equal(shortcut.item.name,app.name);
        });
        const bool hasApp=std::any_of(items.begin()+menuCount,items.end(),[&](const AppItem& item){
            return equal(item.target,app.target)||equal(item.name,app.name);
        });
        if(!hasShortcut&&!hasApp)items.push_back(std::move(app));
    }
    std::stable_sort(items.begin(),items.end(),[](const AppItem& left,const AppItem& right){
        return CompareStringEx(LOCALE_NAME_USER_DEFAULT,NORM_IGNORECASE|SORT_DIGITSASNUMBERS,left.name.c_str(),-1,
            right.name.c_str(),-1,nullptr,nullptr,0)==CSTR_LESS_THAN;
    });
    return items;
}
void launchTarget(const std::wstring& target) {
    const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (result <= 32) log(L"Shell launch failed code=" + std::to_wstring(result));
}
HICON targetIcon(const std::wstring& target) {
    SHFILEINFOW info{};
    if (target.starts_with(L"shell:") || target.starts_with(L"::")) {
        PIDLIST_ABSOLUTE item{};
        if (SUCCEEDED(SHParseDisplayName(target.c_str(), nullptr, &item, 0, nullptr))) {
            SHGetFileInfoW(reinterpret_cast<LPCWSTR>(item), 0, &info, sizeof(info), SHGFI_PIDL | SHGFI_ICON | SHGFI_LARGEICON);
            CoTaskMemFree(item);
        }
    } else {
        SHGetFileInfoW(target.c_str(), 0, &info, sizeof(info), SHGFI_ICON | SHGFI_LARGEICON);
    }
    return info.hIcon;
}
void Metrics::sample() {
    auto count = [](FILETIME value) { return (static_cast<unsigned long long>(value.dwHighDateTime) << 32) | value.dwLowDateTime; };
    FILETIME idle{}, kernel{}, user{};
    if (GetSystemTimes(&idle, &kernel, &user)) {
        auto currentIdle = count(idle), currentWork = count(kernel) + count(user);
        if (work_ && currentWork > work_ && currentIdle >= idle_)
            cpu = static_cast<int>(100 - std::min(100ULL, 100ULL * (currentIdle - idle_) / (currentWork - work_)));
        idle_ = currentIdle; work_ = currentWork;
        if (cpu >= 0) { history.push_back(cpu); if (history.size() > 90) history.pop_front(); }
    }
    MEMORYSTATUSEX memory{sizeof(memory)};
    if (GlobalMemoryStatusEx(&memory)) ram = static_cast<int>(memory.dwMemoryLoad);
}
}

