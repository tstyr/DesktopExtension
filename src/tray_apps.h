#pragma once
#include "common.h"

#include <cstdint>
#include <memory>

namespace dx {
struct TrayIcon {
    TrayIcon(int width,int height,std::vector<std::uint32_t> pixels);
    ~TrayIcon();
    TrayIcon(const TrayIcon&)=delete;
    TrayIcon& operator=(const TrayIcon&)=delete;

    void draw(HDC target,RECT bounds) const;
    bool valid() const{return bitmap_!=nullptr;}
    bool sameImage(const TrayIcon& other) const;

private:
    int width_{},height_{};
    std::vector<std::uint32_t> pixels_;
    HBITMAP bitmap_{};
};

struct TrayItem {
    std::wstring name,help;
    bool invokable{};
    std::vector<int> id;
    std::shared_ptr<const TrayIcon> icon;
    HWND source{};
};

struct TraySnapshot {
    std::vector<TrayItem> items;
    bool available{};
};

struct TrayWorkerState;

class TrayApps {
public:
    ~TrayApps();
    TrayApps()=default;
    TrayApps(const TrayApps&)=delete;
    TrayApps& operator=(const TrayApps&)=delete;

    // The owner receives changed with wParam 1 for an unsuccessful explicit action.
    void start(HWND owner,UINT changed);
    void stop();
    void refresh();
    void invoke(const TrayItem& item);
    std::shared_ptr<const TraySnapshot> snapshot() const;

private:
    std::shared_ptr<TrayWorkerState> state_;
};
}
