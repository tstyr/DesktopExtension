#include <windows.h>
#include <string>
#include <shellapi.h>
#include <fstream>
#include "../src/glass.h"

namespace {
std::wstring scene;
constexpr wchar_t fixtureClass[] = L"DesktopExtension.Test.WindowScenario";
void paintScene(HDC dc, RECT area) {
    const bool light=scene==L"light", busy=scene==L"busy";
    const auto color=[&](int k){
        if(light)return RGB(220-k/3,225-k/5,194-k/5);
        if(busy)return RGB(54+k/7,91-k/4,103+k/7);
        return RGB(23+k/8,49+k/4,55+k/5);
    };
    const int size=12;
    for(int y=0;y<area.bottom;y+=size){
        const int weight=static_cast<int>(y*160/area.bottom);
        auto brush=CreateSolidBrush(color(weight));
        RECT band{0,y,area.right,y+size};FillRect(dc,&band,brush);DeleteObject(brush);
    }
    if(busy){
        auto pen=CreatePen(PS_SOLID,12,RGB(189,139,88));const auto old=SelectObject(dc,pen);
        for(int i=-700;i<area.right;i+=146){
            MoveToEx(dc,i,0,nullptr);LineTo(dc,i+610,area.bottom);
        }
        SelectObject(dc,old);DeleteObject(pen);
    }
    POINT ridge[]{{0,area.bottom*3/5},{area.right/5,area.bottom/2},{area.right*2/5,area.bottom*3/5},
        {area.right*3/4,area.bottom*2/5},{area.right,area.bottom*3/5},{area.right,area.bottom},{0,area.bottom}};
    auto brush=CreateSolidBrush(light?RGB(143,168,145):RGB(18,56,56));
    auto oldBrush=SelectObject(dc,brush);auto oldPen=SelectObject(dc,GetStockObject(NULL_PEN));
    Polygon(dc,ridge,static_cast<int>(std::size(ridge)));
    SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(brush);
}
std::wstring windowClass(HWND hwnd) {
    wchar_t name[160]{};
    GetClassNameW(hwnd,name,static_cast<int>(std::size(name)));
    return name;
}
void showStage(HWND window) {
    const auto bar = FindWindowW(L"DesktopExtension.Bar", nullptr);
    DWORD product{};
    GetWindowThreadProcessId(bar, &product);
    HWND backing{};
    for (auto current = GetTopWindow(nullptr); current; current = GetWindow(current, GW_HWNDNEXT)) {
        DWORD currentProcess{};
        GetWindowThreadProcessId(current, &currentProcess);
        if (product && currentProcess == product && IsWindowVisible(current) &&
            (GetWindowLongPtrW(current, GWL_EXSTYLE) & WS_EX_TOPMOST)) backing = current;
    }
    SetWindowPos(window, backing ? backing : HWND_TOP, 0, 0, 0, 0,
        SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
}
int checkSurface(const std::wstring& path) {
    auto bar=FindWindowW(L"DesktopExtension.Bar",nullptr);
    RECT rect{};
    if(!bar||!IsWindowVisible(bar)||!GetWindowRect(bar,&rect))return 3;
    std::wofstream result(path.c_str());
    if(!result)return 4;
    const POINT corners[]{{rect.left+2,rect.top+2},{rect.right-3,rect.top+2},
        {rect.left+2,rect.bottom-3},{rect.right-3,rect.bottom-3}};
    bool pass=true;
    for(const auto point:corners){
        const auto actual=windowClass(WindowFromPoint(point));
        result<<L"corner "<<point.x<<L","<<point.y<<L" "<<actual<<L"\n";
        pass=pass&&actual==fixtureClass;
    }
    const POINT center{(rect.left+rect.right)/2,(rect.top+rect.bottom)/2};
    auto centerWindow=WindowFromPoint(center);
    const auto centerClass=windowClass(centerWindow);
    result<<L"center "<<centerClass<<L"\n";
    pass=pass&&(GetAncestor(centerWindow,GA_ROOT)==bar||centerClass==L"DesktopExtension.MaterialInput");
    result<<L"width="<<rect.right-rect.left<<L" height="<<rect.bottom-rect.top<<L" dpi="<<GetDpiForWindow(bar)<<L"\n";
    return pass?0:5;
}
int checkGeometry(const std::wstring& path) {
    std::wofstream result(path.c_str());
    if (!result) return 4;
    bool all = true;
    for (const UINT dpi : {96u, 120u, 144u, 192u}) {
        const auto p = [dpi](int value) { return dx::dip(value, dpi); };
        for (const auto& shape : {dx::ui::SurfaceShape{p(570), p(38), p(19)},
            dx::ui::SurfaceShape{p(430), p(362), p(26)}}) {
            const auto region = shape.region();
            bool valid = region && !PtInRegion(region, 2, 2) &&
                !PtInRegion(region, shape.width - 3, 2) &&
                !PtInRegion(region, 2, shape.height - 3) &&
                !PtInRegion(region, shape.width - 3, shape.height - 3) &&
                PtInRegion(region, shape.width / 2, shape.height / 2);
            for (int y = 0; valid && y < shape.height; ++y) {
                for (int x = 0; valid && x < shape.radius + 2; ++x) {
                    const int mirrored = shape.width - 1 - x;
                    valid = (PtInRegion(region, x, y) != FALSE) == shape.contains(x, y) &&
                        (PtInRegion(region, mirrored, y) != FALSE) == shape.contains(mirrored, y);
                }
            }
            if (region) DeleteObject(region);
            result << dpi << L" DPI: " << shape.width << L"x" << shape.height << L" r=" << shape.radius
                << (valid ? L" PASS\n" : L" FAIL\n");
            all = all && valid;
        }
    }
    return all ? 0 : 6;
}
struct SurfaceLocation {
    const wchar_t* className;
    HWND window{};
};
BOOL CALLBACK findChildSurface(HWND window, LPARAM data) {
    auto& location = *reinterpret_cast<SurfaceLocation*>(data);
    if (IsWindowVisible(window) && windowClass(window) == location.className) {
        location.window = window;
        return FALSE;
    }
    return TRUE;
}
BOOL CALLBACK findSurface(HWND window, LPARAM data) {
    if (!findChildSurface(window, data)) return FALSE;
    EnumChildWindows(window, findChildSurface, data);
    return reinterpret_cast<SurfaceLocation*>(data)->window == nullptr;
}
int locateSurface(const std::wstring& path, const wchar_t* className) {
    SurfaceLocation location{className};
    EnumWindows(findSurface, reinterpret_cast<LPARAM>(&location));
    RECT bounds{};
    if (!location.window || !GetWindowRect(location.window, &bounds)) return 7;
    std::wofstream result(path.c_str());
    if (!result) return 4;
    result << bounds.left << L"," << bounds.top << L"," << bounds.right << L"," << bounds.bottom << L"\n";
    return 0;
}
}

LRESULT CALLBACK message(HWND hwnd, UINT event, WPARAM w, LPARAM l) {
    if (event == WM_CLOSE) { DestroyWindow(hwnd); return 0; }
    if (event == WM_DESTROY) { PostQuitMessage(0); return 0; }
    if (event == WM_PAINT) {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(hwnd, &paint);
        RECT bounds{};
        GetClientRect(hwnd, &bounds);
        if(!scene.empty()){
            paintScene(dc,bounds);
            EndPaint(hwnd,&paint);return 0;
        }
        HBRUSH brush = CreateSolidBrush(RGB(34,49,77));
        FillRect(dc, &bounds, brush);
        DeleteObject(brush);
        SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(243,246,255));
        DrawTextW(dc,L"DesktopExtension · native window scenario",-1,&bounds,DT_SINGLELINE|DT_VCENTER|DT_CENTER);
        EndPaint(hwnd,&paint);return 0;
    }
    return DefWindowProcW(hwnd,event,w,l);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,LPWSTR,int) {
    int argc{};
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    const std::wstring mode = argc > 1 ? argv[1] : L"normal";
    const std::wstring detail = argc > 2 ? argv[2] : L"";
    if (argv) LocalFree(argv);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if(mode==L"check-surface")return checkSurface(detail);
    if(mode==L"check-geometry")return checkGeometry(detail);
    if(mode==L"locate-widget")return locateSurface(detail,L"DesktopExtension.Widget");
    if(mode==L"locate-tooltip")return locateSurface(detail,L"DesktopExtension.Tooltip");
    if(mode==L"stage")scene=detail.empty()?L"light":detail;
    WNDCLASSW cls{};cls.hInstance=instance;cls.lpfnWndProc=message;cls.lpszClassName=fixtureClass;
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if (!RegisterClassW(&cls)) return 2;
    int w=GetSystemMetrics(SM_CXSCREEN),h=GetSystemMetrics(SM_CYSCREEN);
    const bool fullscreen=mode==L"fullscreen";
    const bool plain=mode==L"plain";
    const bool stage=!scene.empty();
    HWND window = CreateWindowExW(0,cls.lpszClassName,stage?L"DesktopExtension · controlled render background":L"DesktopExtension · window scenario",
        fullscreen||stage?WS_POPUP:WS_OVERLAPPEDWINDOW,fullscreen||stage?0:w/3,fullscreen||stage?0:plain?80:h-h/3-8,
        fullscreen||stage?w:w/3,fullscreen?h:stage?h-72:h/3,nullptr,nullptr,instance,nullptr);
    if (!window) return 2;
    if (stage) showStage(window);
    else {
        ShowWindow(window,mode==L"maximized"?SW_SHOWMAXIMIZED:SW_SHOWNORMAL);
        SetForegroundWindow(window);
    }
    UpdateWindow(window);
    MSG packet{};
    while(GetMessageW(&packet,nullptr,0,0)>0){TranslateMessage(&packet);DispatchMessageW(&packet);}
    return 0;
}
