#pragma once
#include "common.h"

namespace dx::ui {
inline constexpr int capsuleHeight=40;
inline constexpr int topInset=10;
inline constexpr int dockIcon=40;
inline constexpr int dockIconHover=52;
inline constexpr int panelRadius=23;
inline constexpr int cardRadius=14;
inline constexpr int widthDuration=180;
inline constexpr int openDuration=220;
inline constexpr int closeDuration=180;
inline constexpr int fadeDuration=125;
inline constexpr int dockDuration=195;
inline constexpr int hoverDuration=135;
enum class Glyph {
    search, workspaces, music, chart, clock, bell, controls, wallpaper, cloud, grid, wifi, bluetooth, sound,
    brightness, chevron, back, play, pause, previous, next, close, check, palette, settings, shield, info,
    apps, folder, battery, keyboard, pin, trash, plus, heart, monitor, minus, power
};
struct Theme {
    COLORREF base,card,sidebar,text,quiet,line,accent,hover,raised,focus,track;
};
inline constexpr Theme night{RGB(23,24,27),RGB(34,35,39),RGB(27,28,31),RGB(245,244,247),
    RGB(172,171,184),RGB(56,57,65),RGB(194,180,252),RGB(51,50,60),RGB(41,42,47),RGB(171,152,245),RGB(68,68,77)};
inline constexpr Theme day{RGB(245,245,248),RGB(255,255,255),RGB(235,235,240),RGB(28,27,34),RGB(85,83,99),
    RGB(209,207,219),RGB(98,65,182),RGB(229,224,248),RGB(250,249,253),RGB(109,82,194),RGB(214,211,223)};
COLORREF mix(COLORREF a,COLORREF b,double amount);
void fill(HDC dc,RECT area,COLORREF color);
void card(HDC dc,RECT area,int radius,COLORREF background,COLORREF stroke=CLR_INVALID);
void icon(HDC dc,Glyph glyph,RECT area,COLORREF color);
void label(HDC dc,std::wstring_view value,RECT area,HFONT font,COLORREF color,UINT flags);
void progress(HDC dc,RECT area,int pct,const Theme& theme,bool knob);
double ease(double progress);
void releaseResources();
}
