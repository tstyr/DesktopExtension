#include "desktop/desktop.h"
#include "core/storage.h"
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/implements.h>
#include <shlwapi.h>
#include <unordered_set>

namespace dx {
namespace {
HWND eventTarget{};
void CALLBACK trackEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG object, LONG child, DWORD, DWORD) {
    if (!eventTarget || !hwnd || child != CHILDID_SELF || object != OBJID_WINDOW) return;
    if (event == EVENT_OBJECT_LOCATIONCHANGE && hwnd != GetForegroundWindow()) return;
    PostMessageW(eventTarget, WM_TRACK, 0, 0);
}
bool frameBounds(HWND window, RECT& result) {
    return SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &result, sizeof(result))) ||
        GetWindowRect(window, &result);
}
bool nearMonitor(RECT window, RECT screen) {
    return window.left <= screen.left + 2 && window.top <= screen.top + 2 &&
        window.right >= screen.right - 2 && window.bottom >= screen.bottom - 2;
}
std::wstring className(HWND window) {
    wchar_t name[96]{}; GetClassNameW(window, name, static_cast<int>(std::size(name))); return name;
}
HWND findDesktopHost() {
    HWND progman = FindWindowW(L"Progman", nullptr);
    if (!progman) return nullptr;
    DWORD_PTR ignored{};
    SendMessageTimeoutW(progman, 0x052C, 0xD, 1, SMTO_ABORTIFHUNG | SMTO_BLOCK, 350, &ignored);
    DWORD explorer{}; GetWindowThreadProcessId(progman, &explorer);
    auto shellWorker = [explorer](HWND worker) {
        DWORD pid{}; GetWindowThreadProcessId(worker, &pid);
        return worker && pid == explorer && IsWindowVisible(worker) &&
            !FindWindowExW(worker, nullptr, L"SHELLDLL_DefView", nullptr);
    };
    HWND defView = FindWindowExW(progman, nullptr, L"SHELLDLL_DefView", nullptr);
    if (defView) {
        for (HWND worker = FindWindowExW(progman, nullptr, L"WorkerW", nullptr); worker;
            worker = FindWindowExW(progman, worker, L"WorkerW", nullptr)) {
            if (shellWorker(worker)) return worker;
        }
    }
    for (HWND host = GetTopWindow(nullptr); host; host = GetWindow(host, GW_HWNDNEXT)) {
        if (!FindWindowExW(host, nullptr, L"SHELLDLL_DefView", nullptr)) continue;
        HWND worker = FindWindowExW(nullptr, host, L"WorkerW", nullptr);
        if (shellWorker(worker)) return worker;
    }
    return nullptr;
}
LRESULT CALLBACK videoProc(HWND window, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_NCHITTEST) return HTTRANSPARENT;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_ERASEBKGND) return 1;
    return DefWindowProcW(window, msg, w, l);
}
class EngineEvents final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMFMediaEngineNotify> {
public:
    EngineEvents(HWND owner, HWND video) : owner_(owner), video_(video) {}
    STDMETHODIMP EventNotify(DWORD event, DWORD_PTR, DWORD detail) override {
        if (event == MF_MEDIA_ENGINE_EVENT_CANPLAY || event == MF_MEDIA_ENGINE_EVENT_ERROR ||
            event == MF_MEDIA_ENGINE_EVENT_ENDED || event == MF_MEDIA_ENGINE_EVENT_FIRSTFRAMEREADY)
            PostMessageW(owner_, WM_VIDEO, reinterpret_cast<WPARAM>(video_), MAKELPARAM(event, 0));
        if (event == MF_MEDIA_ENGINE_EVENT_ERROR) error_ = detail;
        return S_OK;
    }
private:
    HWND owner_, video_;
    DWORD error_{};
};
}
void WindowTracker::start(HWND target) {
    eventTarget = target;
    CoCreateInstance(CLSID_VirtualDesktopManager, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&desktops_));
    constexpr DWORD relevant[]{EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND,
        EVENT_SYSTEM_MOVESIZEEND, EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE, EVENT_OBJECT_LOCATIONCHANGE,
        EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED};
    for (DWORD event : relevant) {
        auto hook = SetWinEventHook(event, event, nullptr, trackEvent, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        if (hook) hooks_.push_back(hook);
    }
    refresh();
}
void WindowTracker::stop() {
    for (auto hook : hooks_) UnhookWinEvent(hook);
    hooks_.clear(); eventTarget = nullptr; desktops_.Reset();
}
void WindowTracker::refresh() {
    entries_.clear();
    EnumWindows([](HWND window, LPARAM data) -> BOOL {
        auto& self = *reinterpret_cast<WindowTracker*>(data);
        if (!IsWindowVisible(window) || IsIconic(window)) return TRUE;
        DWORD pid{}; GetWindowThreadProcessId(window, &pid);
        if (!pid || pid == GetCurrentProcessId()) return TRUE;
        const auto name = className(window);
        if (name == L"Progman" || name == L"WorkerW" || name == L"Shell_TrayWnd" || name == L"Shell_SecondaryTrayWnd") return TRUE;
        LONG_PTR styles = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if ((styles & WS_EX_TOOLWINDOW) || (GetWindow(window, GW_OWNER) && !(styles & WS_EX_APPWINDOW))) return TRUE;
        DWORD cloaked{};
        DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        if (cloaked) return TRUE;
        BOOL current = TRUE;
        if (self.desktops_ && SUCCEEDED(self.desktops_->IsWindowOnCurrentVirtualDesktop(window, &current)) && !current) return TRUE;
        auto title = windowText(window);
        if (title.empty()) return TRUE;
        RECT bounds{};
        if (frameBounds(window, bounds)) self.entries_.push_back({window, std::move(title), processPath(window), bounds});
        return TRUE;
    }, reinterpret_cast<LPARAM>(this));
}
bool WindowTracker::overlaps(RECT area) const {
    return std::any_of(entries_.begin(), entries_.end(), [area](const auto& e) { return rectOverlap(e.bounds, area); });
}
bool WindowTracker::fullscreen(HWND window) const {
    if (!window || IsIconic(window) || !IsWindowVisible(window) || IsZoomed(window)) return false;
    auto name = className(window);
    if (name == L"Progman" || name == L"WorkerW" || name == L"Shell_TrayWnd") return false;
    DWORD pid{}; GetWindowThreadProcessId(window, &pid);
    if (pid == GetCurrentProcessId()) return false;
    MONITORINFO monitor{sizeof(monitor)}; RECT rect{};
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONULL), &monitor) ||
        !frameBounds(window, rect) || !nearMonitor(rect, monitor.rcMonitor)) return false;
    return !name.empty();
}
bool knownGame(HWND foreground, const std::wstring& include, const std::wstring& exclude) {
    const auto exe = fs::path(processPath(foreground)).filename().wstring();
    if (exe.empty() || (!exclude.empty() && equal(exe, exclude))) return false;
    if (!include.empty() && equal(exe, include)) return true;
    constexpr std::wstring_view common[]{L"osu!.exe", L"osu.exe", L"eldenring.exe", L"cs2.exe",
        L"VALORANT-Win64-Shipping.exe", L"FortniteClient-Win64-Shipping.exe", L"Overwatch.exe", L"Cyberpunk2077.exe", L"Minecraft.Windows.exe"};
    if (std::any_of(std::begin(common), std::end(common), [&](auto item) { return equal(exe, item); })) return true;
    QUERY_USER_NOTIFICATION_STATE state{};
    // Presentation/fullscreen notifications alone cannot identify a game.
    return SUCCEEDED(SHQueryUserNotificationState(&state)) && state == QUNS_RUNNING_D3D_FULL_SCREEN
        && (className(foreground) == L"UnrealWindow" || className(foreground) == L"UnityWndClass");
}
HWND DesktopHost::attach(HWND child, RECT display) {
    HWND parent = findDesktopHost();
    if (!parent) return nullptr;
    SetLastError(0);
    if (!SetParent(child, parent) && GetLastError() != 0) return nullptr;
    POINT origin{display.left, display.top};
    ScreenToClient(parent, &origin);
    if (!SetWindowPos(child, HWND_BOTTOM, origin.x, origin.y, width(display), height(display), SWP_NOACTIVATE)) return nullptr;
    return parent;
}
void DesktopHost::inspect() {
    HWND host = findDesktopHost();
    log(host ? L"DesktopHost WorkerW available" : L"DesktopHost WorkerW unavailable");
    if (host) {
        RECT rect{}; GetWindowRect(host, &rect);
        log(L"DesktopHost parent=" + className(GetParent(host)) + L" area " +
            std::to_wstring(width(rect)) + L"x" + std::to_wstring(height(rect)));
    }
}
bool Wallpaper::open(const std::wstring& path, RECT monitor) {
    close();
    auto fail = [&](const wchar_t* context, HRESULT result) {
        status_ = std::wstring(context) + L" " + errorHex(result);
        log(L"Wallpaper " + status_); close(); return false;
    };
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        status_ = L"動画ファイルが見つかりません"; return false;
    }
    WNDCLASSW wc{}; wc.hInstance = instance(); wc.lpszClassName = L"DesktopExtension.Video"; wc.lpfnWndProc = videoProc;
    RegisterClassW(&wc);
    HWND desktopHost = findDesktopHost();
    if (!desktopHost) return fail(L"デスクトップ接続不可", HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED));
    child_ = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, wc.lpszClassName, L"DesktopExtension Wallpaper",
        WS_CHILD | WS_CLIPSIBLINGS, 0, 0, width(monitor), height(monitor), desktopHost, nullptr, instance(), nullptr);
    if (!child_) return fail(L"壁紙ウィンドウ作成失敗", HRESULT_FROM_WIN32(GetLastError()));
    parent_ = DesktopHost::attach(child_, monitor);
    if (!parent_) return fail(L"デスクトップ接続失敗", HRESULT_FROM_WIN32(GetLastError()));
    HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    if (FAILED(hr)) return fail(L"Media Foundation 起動失敗", hr);
    started_ = true;
    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT;
    hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0,
        D3D11_SDK_VERSION, &device_, nullptr, nullptr);
    if (FAILED(hr)) return fail(L"GPU 動画デバイス作成失敗", hr);
    ComPtr<ID3D10Multithread> threading;
    if (SUCCEEDED(device_.As(&threading))) threading->SetMultithreadProtected(TRUE);
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIFactory2> factory;
    if (FAILED(hr = device_.As(&dxgi)) || FAILED(hr = dxgi->GetAdapter(&adapter)) ||
        FAILED(hr = adapter->GetParent(IID_PPV_ARGS(&factory)))) return fail(L"GPU 構成失敗", hr);
    DXGI_ADAPTER_DESC adapterInfo{}; adapter->GetDesc(&adapterInfo);
    log(L"Wallpaper D3D11 adapter " + std::wstring(adapterInfo.Description));
    DXGI_SWAP_CHAIN_DESC1 description{};
    description.Width = width(monitor); description.Height = height(monitor);
    description.Format = DXGI_FORMAT_B8G8R8A8_UNORM; description.SampleDesc.Count = 1;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT; description.BufferCount = 2;
    description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    hr = factory->CreateSwapChainForHwnd(device_.Get(), child_, &description, nullptr, nullptr, &swap_);
    if (FAILED(hr)) return fail(L"動画スワップチェーン作成失敗", hr);
    UINT token{};
    ComPtr<IMFAttributes> attributes;
    ComPtr<IMFMediaEngineClassFactory> engineFactory;
    if (FAILED(hr = MFCreateDXGIDeviceManager(&token, &manager_)) ||
        FAILED(hr = manager_->ResetDevice(device_.Get(), token)) ||
        FAILED(hr = MFCreateAttributes(&attributes, 4)) ||
        FAILED(hr = CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(&engineFactory)))) return fail(L"動画エンジン初期化に失敗", hr);
    auto notify = Microsoft::WRL::Make<EngineEvents>(owner_, child_);
    if (!notify) return fail(L"動画コールバック作成失敗", E_OUTOFMEMORY);
    attributes->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, notify.Get());
    attributes->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, manager_.Get());
    attributes->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);
    hr = engineFactory->CreateInstance(MF_MEDIA_ENGINE_REAL_TIME_MODE, attributes.Get(), &engine_);
    if (FAILED(hr)) return fail(L"動画デコード初期化に失敗", hr);
    wchar_t url[32768]{}; DWORD count = static_cast<DWORD>(std::size(url));
    if (FAILED(hr = UrlCreateFromPathW(path.c_str(), url, &count, 0))) return fail(L"動画ファイル指定が無効", hr);
    BSTR source = SysAllocString(url);
    if (!source) return fail(L"動画ファイル指定が無効", E_OUTOFMEMORY);
    engine_->SetMuted(TRUE); engine_->SetLoop(TRUE); engine_->SetPreload(MF_MEDIA_ENGINE_PRELOAD_AUTOMATIC);
    hr = engine_->SetSource(source);
    SysFreeString(source);
    if (FAILED(hr)) return fail(L"動画ファイルを開けません", hr);
    status_ = L"動画を準備中";
    log(L"Wallpaper host attached; Media Foundation D3D11 frame server");
    return true;
}
void Wallpaper::close() {
    if (frames_) {
        std::wstring result=L"Wallpaper submitted frames="+std::to_wstring(frames_);
        ComPtr<IMFMediaEngineEx> statistics;
        if(engine_&&SUCCEEDED(engine_.As(&statistics))){
            for(auto [key,label]:{std::pair{MF_MEDIA_ENGINE_STATISTIC_FRAMES_RENDERED,L", engine rendered="},
                                 std::pair{MF_MEDIA_ENGINE_STATISTIC_FRAMES_DROPPED,L", engine dropped="}}){
                PROPVARIANT data{};
                if(SUCCEEDED(statistics->GetStatistics(key,&data))){
                    if(data.vt==VT_UI4)result+=label+std::to_wstring(data.ulVal);
                    if(data.vt==VT_UI8)result+=label+std::to_wstring(data.uhVal.QuadPart);
                }
                PropVariantClear(&data);
            }
        }
        log(result);
    }
    if (engine_) { engine_->Shutdown(); engine_.Reset(); }
    swap_.Reset(); manager_.Reset(); device_.Reset();
    if (child_ && IsWindow(child_)) DestroyWindow(child_);
    child_ = nullptr; parent_ = nullptr;
    if (started_) MFShutdown();
    started_ = loaded_ = false; paused_ = true; resumeAt_ = frames_ = 0;
}
void Wallpaper::show(bool value) {
    if (child_ && IsWindow(child_)) ShowWindow(child_, value ? SW_SHOWNOACTIVATE : SW_HIDE);
}
bool Wallpaper::reconnect(RECT display) {
    if (!child_ || !IsWindow(child_)) return false;
    parent_ = DesktopHost::attach(child_, display);
    if (!parent_) { close(); status_ = L"デスクトップへの再接続に失敗"; return false; }
    return SUCCEEDED(swap_->ResizeBuffers(0, width(display), height(display), DXGI_FORMAT_UNKNOWN, 0));
}
bool Wallpaper::event(UINT event, DWORD) {
    if (!engine_) return false;
    if (event == MF_MEDIA_ENGINE_EVENT_ERROR) {
        ComPtr<IMFMediaError> error; engine_->GetError(&error);
        const HRESULT hr = error ? error->GetExtendedErrorCode() : E_FAIL;
        status_ = L"動画を再生できません " + errorHex(hr);
        log(L"Wallpaper decode failure " + errorHex(hr));
        close(); return false;
    }
    if (event == MF_MEDIA_ENGINE_EVENT_CANPLAY && !loaded_) {
        loaded_ = engine_->HasVideo() != FALSE;
        if (!loaded_) { status_ = L"動画トラックがありません"; close(); return false; }
        DWORD w{}, h{}; engine_->GetNativeVideoSize(&w, &h);
        log(L"Wallpaper can play " + std::to_wstring(w) + L"x" + std::to_wstring(h));
    }
    return loaded_;
}
void Wallpaper::updatePolicy(bool suspend, ULONGLONG now) {
    if (!loaded_ || !engine_) return;
    if (suspend) {
        resumeAt_ = now + 500;
        if (!paused_ && SUCCEEDED(engine_->Pause())) {
            paused_ = true; status_ = L"動画を一時停止中";
            log(L"Wallpaper paused; submitted frames=" + std::to_wstring(frames_));
        }
    } else if (paused_ && now >= resumeAt_ && SUCCEEDED(engine_->Play())) {
        paused_ = false; status_ = L"動画を再生中";
        log(L"Wallpaper playing");
    }
}
void Wallpaper::render() {
    if (!loaded_ || paused_ || !child_ || !IsWindow(child_)) return;
    LONGLONG pts{};
    if (engine_->OnVideoStreamTick(&pts) != S_OK) return;
    ComPtr<ID3D11Texture2D> frame;
    HRESULT hr = swap_->GetBuffer(0, IID_PPV_ARGS(&frame));
    if (SUCCEEDED(hr)) {
        RECT area{}; GetClientRect(child_, &area);
        DWORD vw{}, vh{}; engine_->GetNativeVideoSize(&vw, &vh);
        MFVideoNormalizedRect source{0, 0, 1, 1};
        if (vw && vh && height(area) && width(area)) {
            float viewport = static_cast<float>(width(area)) / height(area);
            float aspect = static_cast<float>(vw) / vh;
            if (aspect > viewport) { source.left = (1.0f - viewport / aspect) / 2; source.right -= source.left; }
            else { source.top = (1.0f - aspect / viewport) / 2; source.bottom -= source.top; }
        }
        MFARGB border{0, 0, 0, 255};
        hr = engine_->TransferVideoFrame(frame.Get(), &source, &area, &border);
        if (SUCCEEDED(hr)) hr = swap_->Present(0, 0);
    }
    if (SUCCEEDED(hr)) {
        if (++frames_ == 1) {
            show(true);
            log(L"Wallpaper first frame presented");
        }
    } else if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        status_ = L"GPU デバイスが切断されました " + errorHex(hr);
        log(L"Wallpaper device lost " + errorHex(hr)); close();
    }
}
HRESULT Wallpaper::staticImage(const std::wstring& path, HMONITOR monitor) {
    ComPtr<IDesktopWallpaper> desktop;
    HRESULT hr = CoCreateInstance(CLSID_DesktopWallpaper, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&desktop));
    if (FAILED(hr)) return hr;
    MONITORINFO info{sizeof(info)};
    if (!monitor || !GetMonitorInfoW(monitor, &info)) return E_INVALIDARG;
    UINT count{};
    hr = desktop->GetMonitorDevicePathCount(&count);
    if (FAILED(hr)) return hr;
    for (UINT i = 0; i < count; ++i) {
        PWSTR device{};
        if (FAILED(desktop->GetMonitorDevicePathAt(i, &device))) continue;
        RECT rect{};
        if (device && *device && desktop->GetMonitorRECT(device, &rect) == S_OK && EqualRect(&rect, &info.rcMonitor)) {
            hr = desktop->SetWallpaper(device, path.c_str());
            CoTaskMemFree(device);
            return hr;
        }
        CoTaskMemFree(device);
    }
    log(L"Wallpaper monitor unavailable; applying the image to all monitors");
    return desktop->SetWallpaper(nullptr, path.c_str());
}
namespace {
HRESULT audioEnumerator(ComPtr<IMMDeviceEnumerator>& enumerator) {
    return CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&enumerator));
}
}
HRESULT defaultVolume(float& volume, bool& muted, const float* setVolume, const bool* setMute) {
    ComPtr<IMMDeviceEnumerator> enumerator; ComPtr<IMMDevice> device; ComPtr<IAudioEndpointVolume> endpoint;
    HRESULT hr = audioEnumerator(enumerator);
    if (FAILED(hr) ||
        FAILED(hr = enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &device)) ||
        FAILED(hr = device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr,
            reinterpret_cast<void**>(endpoint.GetAddressOf())))) return hr;
    if (setVolume && FAILED(hr = endpoint->SetMasterVolumeLevelScalar(*setVolume, nullptr))) return hr;
    if (setMute && FAILED(hr = endpoint->SetMute(*setMute, nullptr))) return hr;
    BOOL mute{};
    if (SUCCEEDED(hr = endpoint->GetMasterVolumeLevelScalar(&volume))) hr = endpoint->GetMute(&mute);
    muted = mute != FALSE;
    return hr;
}
std::wstring outputDevices() {
    ComPtr<IMMDeviceEnumerator> enumerator; ComPtr<IMMDeviceCollection> devices; ComPtr<IMMDevice> current;
    if (FAILED(audioEnumerator(enumerator)) || FAILED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)))
        return L"出力デバイスを取得できません";
    LPWSTR currentId{};
    if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &current))) current->GetId(&currentId);
    UINT count{}; devices->GetCount(&count);
    std::wstring output;
    for (UINT i = 0; i < count; ++i) {
        ComPtr<IMMDevice> device; ComPtr<IPropertyStore> props;
        if (FAILED(devices->Item(i, &device)) || FAILED(device->OpenPropertyStore(STGM_READ, &props))) continue;
        PROPVARIANT value{}; LPWSTR id{}; device->GetId(&id);
        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR) {
            output += value.pwszVal;
            if (id && currentId && equal(id, currentId)) output += L" （既定）";
            output += L"\r\n";
        }
        PropVariantClear(&value); CoTaskMemFree(id);
    }
    CoTaskMemFree(currentId);
    return output.empty() ? L"有効な音声出力がありません" : output;
}
}
