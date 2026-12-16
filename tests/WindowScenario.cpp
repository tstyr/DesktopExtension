#include <windows.h>
#include <string>
#include <shellapi.h>

LRESULT CALLBACK message(HWND hwnd, UINT event, WPARAM w, LPARAM l) {
    if (event == WM_CLOSE) { DestroyWindow(hwnd); return 0; }
    if (event == WM_DESTROY) { PostQuitMessage(0); return 0; }
    if (event == WM_PAINT) {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(hwnd, &paint);
        RECT bounds{};
        GetClientRect(hwnd, &bounds);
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
    if (argv) LocalFree(argv);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSW cls{};cls.hInstance=instance;cls.lpfnWndProc=message;cls.lpszClassName=L"DesktopExtension.Test.WindowScenario";
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if (!RegisterClassW(&cls)) return 2;
    int w=GetSystemMetrics(SM_CXSCREEN),h=GetSystemMetrics(SM_CYSCREEN);
    const bool fullscreen=mode==L"fullscreen";
    const bool plain=mode==L"plain";
    HWND window = CreateWindowExW(0,cls.lpszClassName,L"DesktopExtension · window scenario",
        fullscreen?WS_POPUP:WS_OVERLAPPEDWINDOW,fullscreen?0:w/3,fullscreen?0:plain?80:h-h/3-8,
        fullscreen?w:w/3,fullscreen?h:h/3,nullptr,nullptr,instance,nullptr);
    if (!window) return 2;
    ShowWindow(window,mode==L"maximized"?SW_SHOWMAXIMIZED:SW_SHOWNORMAL);
    SetForegroundWindow(window);
    UpdateWindow(window);
    MSG packet{};
    while(GetMessageW(&packet,nullptr,0,0)>0){TranslateMessage(&packet);DispatchMessageW(&packet);}
    return 0;
}
