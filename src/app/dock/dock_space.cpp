#include "app/dock/dock_space.h"

namespace dx {
DockState dockState(const DockSituation& now) {
    if(now.suppressed)return DockState::hidden;
    if(now.alwaysShown||!now.overlapped)return DockState::expanded;
    return now.forced||now.menuOpen?DockState::peek:DockState::collapsed;
}

std::optional<bool> dockSpaceWanted(DockState state) {
    if(state==DockState::hidden)return std::nullopt;
    return state==DockState::expanded;
}

bool SettledChange::update(bool wanted,bool current,bool busy,ULONGLONG now) {
    if(wanted==current){reset();return false;}
    if(!wish_||*wish_!=wanted){wish_=wanted;since_=now;return false;}
    if(busy){since_=now;return false;}
    if(now-since_<settleMs)return false;
    reset();
    return true;
}

LONG dockBottomEdge(RECT monitor,RECT work,bool taskbarHidden,std::optional<LONG> reservedBottom) {
    if(taskbarHidden)return monitor.bottom;
    return reservedBottom?*reservedBottom:work.bottom;
}

RECT dockReservation(RECT offered,LONG dockEdge,int height,int margin,int gap) {
    const LONG top=dockEdge-margin-height-gap;
    return {offered.left,std::min(top,offered.bottom),offered.right,offered.bottom};
}
}
