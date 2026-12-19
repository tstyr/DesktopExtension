#include <windows.h>
#include <shellapi.h>
#include "services/tray_apps.h"
#include "services/tray_icon_render.h"

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string_view>

namespace {
constexpr wchar_t fixtureClass[] = L"DesktopExtension.Test.TrayAppScenario";
constexpr UINT trayCallback = WM_APP + 1;
constexpr UINT fixtureCommand = WM_APP + 2;
constexpr UINT snapshotChanged = WM_APP + 3;
constexpr UINT_PTR watchdog = 1;
constexpr UINT watchdogMs = 5 * 60 * 1000;
constexpr unsigned iconCount = 8;
constexpr int iconSize = 32;

enum class Command : WPARAM { add = 1, modify, remove, report, quit };

std::wstring fixtureLabel(unsigned id, unsigned revision) {
    auto name = L"DX Tray Fixture " + std::to_wstring(id);
    if (revision) name += L" Updated " + std::to_wstring(revision);
    return name;
}

struct Event {
    UINT id{};
    UINT code{};
};

constexpr Event decodeEvent(bool version4, WPARAM wParam, LPARAM lParam) {
    if (version4) return {HIWORD(lParam), LOWORD(lParam)};
    return {static_cast<UINT>(wParam), static_cast<UINT>(lParam)};
}

const char* eventName(UINT code) {
    switch (code) {
    case NIN_SELECT: return "select";
    case NIN_KEYSELECT: return "key-select";
    case NIN_POPUPOPEN: return "popup-open";
    case NIN_POPUPCLOSE: return "popup-close";
    case WM_CONTEXTMENU: return "context-menu";
    case WM_LBUTTONUP: return "left-up";
    case WM_RBUTTONUP: return "right-up";
    default: return nullptr;
    }
}

constexpr DWORD iconColor(unsigned id, unsigned revision, int x, int y) {
    constexpr std::array<DWORD, iconCount> colors{
        0xff165ec4, 0xffc4295b, 0xff007f6a, 0xff8554b7,
        0xffa84d12, 0xff007988, 0xff3f782b, 0xff745351
    };
    if (x < 2 || y < 2 || x >= iconSize - 2 || y >= iconSize - 2) return 0xff181c25;
    const int markX = static_cast<int>(id - 1) * 3 + 4;
    if (y >= 20 && y < 26 && x >= markX && x < markX + 3) return 0xffffffff;
    if (x >= 5 && x <= 26 && y >= 5 && y <= 15) return revision % 2 ? 0xffefc946 : colors[id - 1];
    return colors[id - 1];
}

HICON makeIcon(unsigned id, unsigned revision) {
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = iconSize;
    info.bmiHeader.biHeight = -iconSize;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits{};
    const HBITMAP color = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const std::array<unsigned char, iconSize * iconSize / 8> maskBits{};
    const HBITMAP mask = CreateBitmap(iconSize, iconSize, 1, 1, maskBits.data());
    HICON result{};
    if (color && mask && bits) {
        auto* pixels = static_cast<DWORD*>(bits);
        for (int y = 0; y < iconSize; ++y)
            for (int x = 0; x < iconSize; ++x) pixels[y * iconSize + x] = iconColor(id, revision, x, y);
        ICONINFO icon{TRUE, 0, 0, mask, color};
        result = CreateIconIndirect(&icon);
    }
    if (mask) DeleteObject(mask);
    if (color) DeleteObject(color);
    return result;
}

HRESULT notificationRectangle(HWND owner, unsigned id, RECT& rect) {
    NOTIFYICONIDENTIFIER query{};
    query.cbSize = sizeof(query);
    query.hWnd = owner;
    query.uID = id;
    return Shell_NotifyIconGetRect(&query, &rect);
}

struct TrayIcon {
    unsigned revision{};
    bool registered{};
    bool version4{};
};

class Fixture {
public:
    int run(unsigned size);
private:
    static LRESULT CALLBACK wndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handle(UINT message, WPARAM wParam, LPARAM lParam);
    bool apply(Command command, unsigned id);
    bool add(unsigned id);
    bool modify(unsigned id);
    bool remove(unsigned id);
    bool setGraphic(DWORD action, unsigned id, unsigned revision);
    void report(unsigned id) const;

    HWND hwnd_{};
    UINT taskbarCreated_{};
    std::array<TrayIcon, iconCount> icons_{};
};

bool Fixture::setGraphic(DWORD action, unsigned id, unsigned revision) {
    const HICON icon = makeIcon(id, revision);
    if (!icon) return false;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = hwnd_;
    data.uID = id;
    data.uFlags = NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    if (action == NIM_ADD) {
        data.uFlags |= NIF_MESSAGE;
        data.uCallbackMessage = trayCallback;
    }
    data.hIcon = icon;
    wcsncpy_s(data.szTip, fixtureLabel(id, revision).c_str(), _TRUNCATE);
    const bool ok = Shell_NotifyIconW(action, &data) != FALSE;
    DestroyIcon(icon);
    return ok;
}

bool Fixture::add(unsigned id) {
    auto& item = icons_[id - 1];
    if (item.registered) return false;
    item.registered = setGraphic(NIM_ADD, id, item.revision);
    if (item.registered) {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof(data);
        data.hWnd = hwnd_;
        data.uID = id;
        data.uVersion = NOTIFYICON_VERSION_4;
        item.version4 = Shell_NotifyIconW(NIM_SETVERSION, &data) != FALSE;
    }
    std::printf("{\"kind\":\"add\",\"id\":%u,\"revision\":%u,\"ok\":%s,\"version4\":%s}\n",
        id, item.revision, item.registered ? "true" : "false", item.version4 ? "true" : "false");
    std::fflush(stdout);
    return item.registered;
}

bool Fixture::modify(unsigned id) {
    auto& item = icons_[id - 1];
    if (!item.registered) return false;
    const bool ok = setGraphic(NIM_MODIFY, id, item.revision + 1);
    if (ok) ++item.revision;
    std::printf("{\"kind\":\"modify\",\"id\":%u,\"revision\":%u,\"ok\":%s}\n",
        id, item.revision, ok ? "true" : "false");
    std::fflush(stdout);
    return ok;
}

bool Fixture::remove(unsigned id) {
    auto& item = icons_[id - 1];
    if (!item.registered) return false;
    NOTIFYICONDATAW data{};
    data.cbSize = sizeof(data);
    data.hWnd = hwnd_;
    data.uID = id;
    const bool ok = Shell_NotifyIconW(NIM_DELETE, &data) != FALSE;
    if (ok) item = {};
    std::printf("{\"kind\":\"delete\",\"id\":%u,\"ok\":%s}\n", id, ok ? "true" : "false");
    std::fflush(stdout);
    return ok;
}

void Fixture::report(unsigned id) const {
    RECT rect{};
    const auto hr = notificationRectangle(hwnd_, id, rect);
    std::printf("{\"kind\":\"rectangle\",\"id\":%u,\"hresult\":\"0x%08lX\",\"rect\":[%ld,%ld,%ld,%ld]}\n",
        id, static_cast<unsigned long>(hr), rect.left, rect.top, rect.right, rect.bottom);
    std::fflush(stdout);
}

bool Fixture::apply(Command command, unsigned id) {
    if (command == Command::quit) return DestroyWindow(hwnd_) != FALSE;
    if (!id || id > icons_.size()) return false;
    switch (command) {
    case Command::add: return add(id);
    case Command::modify: return modify(id);
    case Command::remove: return remove(id);
    case Command::report: report(id); return true;
    case Command::quit: return false;
    }
    return false;
}

LRESULT CALLBACK Fixture::wndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    auto* fixture = reinterpret_cast<Fixture*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        fixture = static_cast<Fixture*>(reinterpret_cast<const CREATESTRUCTW*>(lParam)->lpCreateParams);
        fixture->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(fixture));
    }
    return fixture ? fixture->handle(message, wParam, lParam) : DefWindowProcW(hwnd, message, wParam, lParam);
}

LRESULT Fixture::handle(UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == trayCallback) {
        const auto version4 = decodeEvent(true, wParam, lParam);
        const auto event = version4.id && version4.id <= icons_.size() && icons_[version4.id - 1].version4
            ? version4 : decodeEvent(false, wParam, lParam);
        if (event.id && event.id <= icons_.size() && icons_[event.id - 1].registered) {
            if (const auto* name = eventName(event.code)) {
                std::printf("{\"kind\":\"callback\",\"id\":%u,\"event\":\"%s\",\"code\":%u}\n",
                    event.id, name, event.code);
                std::fflush(stdout);
            }
        }
        return 0;
    }
    if (message == fixtureCommand) {
        const auto command = static_cast<Command>(wParam);
        if (command != Command::quit) SetTimer(hwnd_, watchdog, watchdogMs, nullptr);
        return apply(command, static_cast<unsigned>(lParam));
    }
    if (taskbarCreated_ && message == taskbarCreated_) {
        for (unsigned id = 1; id <= icons_.size(); ++id) {
            auto& item = icons_[id - 1];
            if (item.registered) {
                item.registered = false;
                item.version4 = false;
                add(id);
            }
        }
        return 0;
    }
    if (message == WM_TIMER && wParam == watchdog) {
        DestroyWindow(hwnd_);
        return 0;
    }
    if (message == WM_DESTROY) {
        KillTimer(hwnd_, watchdog);
        for (unsigned id = 1; id <= icons_.size(); ++id) {
            if (icons_[id - 1].registered) remove(id);
        }
        std::puts("{\"kind\":\"stopped\"}");
        std::fflush(stdout);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

int Fixture::run(unsigned size) {
    if (FindWindowW(fixtureClass, nullptr)) {
        std::fputs("A tray fixture is already running.\n", stderr);
        return 1;
    }
    taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
    const auto module = GetModuleHandleW(nullptr);
    WNDCLASSW cls{};
    cls.hInstance = module;
    cls.lpfnWndProc = wndProc;
    cls.lpszClassName = fixtureClass;
    if (!RegisterClassW(&cls)) return 1;
    if (!CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, fixtureClass, fixtureClass, WS_POPUP,
        0, 0, 0, 0, nullptr, nullptr, module, this)) return 1;
    if (!SetTimer(hwnd_, watchdog, watchdogMs, nullptr)) {
        DestroyWindow(hwnd_);
        return 1;
    }
    for (unsigned id = 1; id <= size; ++id) {
        if (!add(id)) {
            DestroyWindow(hwnd_);
            return 1;
        }
    }
    std::printf("{\"kind\":\"ready\",\"pid\":%lu,\"count\":%u}\n", GetCurrentProcessId(), size);
    std::fflush(stdout);
    MSG msg{};
    BOOL received{};
    while ((received = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (received == -1) {
        if (IsWindow(hwnd_)) DestroyWindow(hwnd_);
        return 1;
    }
    return static_cast<int>(msg.wParam);
}

bool checkRenderedIcon() {
    constexpr std::uint32_t foreground = 0xff112233, background = 0xff334455;
    const dx::TrayIcon icon(2, 2, {foreground, 0, foreground, foreground});
    const dx::TrayIcon copy(2, 2, {foreground, 0, foreground, foreground});
    const dx::TrayIcon update(2, 2, {background, 0, foreground, foreground});
    if (!icon.sameImage(copy) || icon.sameImage(update)) return false;

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = 2;
    info.bmiHeader.biHeight = -2;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits{};
    const HBITMAP surface = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const HDC dc = CreateCompatibleDC(nullptr);
    bool ok{};
    if (surface && dc && bits) {
        auto* pixels = static_cast<std::uint32_t*>(bits);
        for (unsigned i = 0; i < 4; ++i) pixels[i] = background;
        const HGDIOBJ old = SelectObject(dc, surface);
        if (old) {
            icon.draw(dc, {0, 0, 2, 2});
            GdiFlush();
            constexpr auto rgb = 0x00ffffff;
            ok = (pixels[0] & rgb) == (foreground & rgb) && (pixels[1] & rgb) == (background & rgb);
            SelectObject(dc, old);
        }
    }
    if (dc) DeleteDC(dc);
    if (surface) DeleteObject(surface);
    return ok;
}

bool checkTrayContrast() {
    constexpr std::uint32_t bg=0xff222222, white=0xffffffff, badge=0xfffc9a03;
    constexpr std::uint32_t light=0x00eaeef1, dark=0x0020242a, mask=0x00ffffff;
    std::vector<std::uint32_t> source{
        bg,0xff888888,bg,bg,bg,bg,bg,
        bg,white,bg,badge,badge,badge,bg,
        bg,white,bg,badge,white,badge,bg,
        bg,0xff888888,bg,badge,badge,badge,bg,
        bg,bg,bg,bg,bg,bg,bg,
    };
    dx::recoverTrayAlpha(source,bg);
    const auto edge=source[1]>>24;
    if(source[0]||edge<100||edge>140||source[8]!=white)return false;
    const dx::TrayIcon icon(7,5,std::move(source));

    BITMAPINFO info{};
    info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=14;
    info.bmiHeader.biHeight=-10;
    info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;
    void* bits{};
    const auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    const auto dc=CreateCompatibleDC(nullptr);
    bool ok=false;
    if(bitmap&&dc&&bits){
        auto* pixels=static_cast<std::uint32_t*>(bits);
        const auto old=SelectObject(dc,bitmap);
        if(old&&old!=HGDI_ERROR){
            const auto render=[&](RECT area,dx::TrayIconColors colors){
                std::fill_n(pixels,140,0x000e2318);
                icon.draw(dc,area,colors);
                GdiFlush();
            };
            render({0,0,7,5},{RGB(32,36,42),RGB(234,238,241),true});
            const auto themedStroke=pixels[14+1]&mask;
            const auto themedEdge=pixels[1]&mask;
            const auto colored=pixels[14+3]&mask;
            const auto inset=pixels[28+4]&mask;
            ok=themedStroke==dark&&themedEdge>dark&&themedEdge<light&&
                ((colored>>16)&255)>235&&(colored&255)<20&&inset==(white&mask)&&
                (pixels[0]&mask)==0x000e2318;
            render({0,0,7,5},{RGB(241,243,246),RGB(32,36,42),true});
            ok=ok&&(pixels[14+1]&mask)==(white&mask);
            render({0,0,14,10},{RGB(32,36,42),RGB(234,238,241),true});
            const auto scaledEdge=pixels[4*14+1]&mask;
            ok=ok&&scaledEdge>dark&&scaledEdge<light;
            SelectObject(dc,old);
        }
    }
    if(dc)DeleteDC(dc);
    if(bitmap)DeleteObject(bitmap);
    return ok;
}

int selfTest() {
    const auto modern = decodeEvent(true, 0, MAKELPARAM(WM_CONTEXTMENU, 5));
    const auto legacy = decodeEvent(false, 6, WM_LBUTTONUP);
    if (modern.id != 5 || modern.code != WM_CONTEXTMENU || legacy.id != 6 || legacy.code != WM_LBUTTONUP) return 1;
    if (iconColor(1, 0, 5, 5) == iconColor(1, 1, 5, 5) ||
        iconColor(1, 0, 5, 5) == iconColor(2, 0, 5, 5)) return 1;
    const auto icon = makeIcon(1, 0);
    if (!icon) return 1;
    ICONINFO info{};
    bool ok = GetIconInfo(icon, &info) != FALSE;
    if (ok) {
        BITMAP bitmap{};
        ok = GetObjectW(info.hbmColor, sizeof(bitmap), &bitmap) == sizeof(bitmap) &&
            bitmap.bmWidth == iconSize && bitmap.bmHeight == iconSize;
    }
    if (info.hbmMask) DeleteObject(info.hbmMask);
    if (info.hbmColor) DeleteObject(info.hbmColor);
    DestroyIcon(icon);
    return ok && checkRenderedIcon() && checkTrayContrast() ? 0 : 1;
}

int observe(unsigned id) {
    const auto hwnd = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
        GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) return 1;
    dx::TrayApps source;
    source.start(hwnd, snapshotChanged);
    std::puts(R"({"kind":"provider-ready"})");
    std::fflush(stdout);

    const auto originalLabel = fixtureLabel(id, 0);
    const auto updatedLabel = fixtureLabel(id, 1);
    std::shared_ptr<const dx::TrayIcon> original;
    HWND fixture{};
    const ULONGLONG deadline = GetTickCount64() + 60000;
    unsigned stage{};
    bool reportedBitmap{}, reportedLabel{};
    while (GetTickCount64() < deadline) {
        if (const auto items = source.snapshot(); items && items->available) {
            const dx::TrayItem* before{};
            const dx::TrayItem* after{};
            for (const auto& item : items->items) {
                if (item.name == originalLabel) before = &item;
                if (item.name == updatedLabel) after = &item;
            }
            if (!stage && before && before->icon) {
                original = before->icon;
                fixture = FindWindowW(fixtureClass, nullptr);
                stage = 1;
                std::puts(R"({"kind":"provider-stage","state":"added","bitmap":true})");
                std::fflush(stdout);
            }
            const auto* updated = after ? after : before;
            if (stage == 1 && updated) {
                if (after && !reportedLabel) {
                    reportedLabel = true;
                    std::puts(R"({"kind":"provider-stage","state":"label-updated"})");
                    std::fflush(stdout);
                }
                if (updated->icon && !reportedBitmap && !original->sameImage(*updated->icon)) {
                    reportedBitmap = true;
                    std::puts(R"({"kind":"provider-stage","state":"bitmap-updated"})");
                    std::fflush(stdout);
                }
            }
            if (stage == 1 && reportedLabel && reportedBitmap) {
                stage = 2;
                std::puts(R"({"kind":"provider-stage","state":"updated","bitmapChanged":true})");
                std::fflush(stdout);
            }
            RECT removedBounds{};
            if (stage >= 1 && !before && !after && fixture &&
                FAILED(notificationRectangle(fixture, id, removedBounds))) {
                stage = 3;
                std::puts(R"({"kind":"provider-stage","state":"removed"})");
                std::fflush(stdout);
                break;
            }
        }
        const auto now = GetTickCount64();
        if (now >= deadline || MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(deadline - now),
            QS_POSTMESSAGE, MWMO_INPUTAVAILABLE) != WAIT_OBJECT_0) break;
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    }
    source.stop();
    DestroyWindow(hwnd);
    if (stage != 3 || !reportedLabel || !reportedBitmap)
        std::fprintf(stderr, "Provider observation ended at stage %u; label=%d bitmap=%d.\n", stage, reportedLabel, reportedBitmap);
    return stage == 3 && reportedLabel && reportedBitmap ? 0 : 1;
}

unsigned parseId(const wchar_t* value) {
    wchar_t* end{};
    errno = 0;
    const unsigned long number = std::wcstoul(value, &end, 10);
    return !errno && end != value && !*end && number <= iconCount ? number : 0;
}

int control(std::wstring_view name, unsigned id) {
    Command command{};
    if (name == L"add") command = Command::add;
    else if (name == L"modify") command = Command::modify;
    else if (name == L"remove") command = Command::remove;
    else if (name == L"report") command = Command::report;
    else if (name == L"quit") command = Command::quit;
    else return 2;
    if (command != Command::quit && !id) return 2;
    const HWND target = FindWindowW(fixtureClass, nullptr);
    DWORD_PTR result{};
    return target && SendMessageTimeoutW(target, fixtureCommand, static_cast<WPARAM>(command), id,
        SMTO_ABORTIFHUNG | SMTO_BLOCK, 2500, &result) && result ? 0 : 1;
}
}

int wmain(int argc, wchar_t** argv) {
    if (argc == 2 && std::wstring_view(argv[1]) == L"--self-test") return selfTest();
    if ((argc == 2 || argc == 3) && std::wstring_view(argv[1]) == L"--interactive") {
        const unsigned count = argc == 3 ? parseId(argv[2]) : 1;
        if (count) return Fixture{}.run(count);
    }
    if (argc == 3 && std::wstring_view(argv[1]) == L"--observe") {
        const auto id = parseId(argv[2]);
        if (id) return observe(id);
    }
    if ((argc == 3 || argc == 4) && std::wstring_view(argv[1]) == L"--command")
        return control(argv[2], argc == 4 ? parseId(argv[3]) : 0);
    std::fputs("TrayAppScenario --self-test | --interactive [count] | --observe <id> | --command add|modify|remove|report <id> | --command quit\n", stderr);
    return 2;
}
