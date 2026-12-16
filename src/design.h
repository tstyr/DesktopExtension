#pragma once
#include "common.h"

namespace dx::ui {
inline constexpr int capsuleHeight=38;
inline constexpr int topInset=10;
inline constexpr int dockIcon=42;
inline constexpr int dockIconHover=52;
inline constexpr int panelRadius=26;
inline constexpr int cardRadius=14;
inline constexpr int widthDuration=180;
inline constexpr int openDuration=245;
inline constexpr int closeDuration=194;
inline constexpr int fadeDuration=150;
inline constexpr int dockDuration=195;
inline constexpr int hoverDuration=146;
enum class Glyph {
    search, workspaces, music, chart, clock, bell, controls, wallpaper, cloud, grid, wifi, bluetooth, sound,
    brightness, chevron, back, play, pause, previous, next, close, check, palette, settings, shield, info,
    apps, folder, battery, keyboard, pin, trash, plus, heart, monitor, minus, power
};
struct Theme {
    COLORREF base,card,sidebar,text,quiet,line,accent,hover,raised,focus,track;
};
inline constexpr Theme night{RGB(21,34,31),RGB(33,54,47),RGB(28,46,40),RGB(241,248,241),
    RGB(176,199,186),RGB(64,90,78),RGB(179,236,210),RGB(50,82,69),RGB(40,65,55),RGB(176,230,205),RGB(66,93,81)};
inline constexpr Theme day{RGB(238,245,238),RGB(249,252,247),RGB(223,237,228),RGB(18,42,33),RGB(66,93,82),
    RGB(174,204,190),RGB(25,102,76),RGB(202,232,215),RGB(231,243,231),RGB(50,137,103),RGB(184,213,198)};
COLORREF mix(COLORREF a,COLORREF b,double amount);
void fill(HDC dc,RECT area,COLORREF color);
void card(HDC dc,RECT area,int radius,COLORREF background,COLORREF stroke=CLR_INVALID);
void icon(HDC dc,Glyph glyph,RECT area,COLORREF color);
void label(HDC dc,std::wstring_view value,RECT area,HFONT font,COLORREF color,UINT flags);
void progress(HDC dc,RECT area,int pct,const Theme& theme,bool knob);
double ease(double progress);
void releaseResources();
}
