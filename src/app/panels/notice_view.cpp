#include "app/panels/notice_view.h"

namespace dx {
NoticeMode noticeMode(const ServiceSnapshot& snapshot) {
    return !snapshot.notificationEnabled?NoticeMode::off:snapshot.access!=1?NoticeMode::blocked:NoticeMode::list;
}
std::vector<Notice> noticeRows(const ServiceSnapshot& snapshot,bool history) {
    if(noticeMode(snapshot)!=NoticeMode::list)return {};
    auto rows=history?std::vector<Notice>(snapshot.recent.begin(),snapshot.recent.end()):snapshot.notices;
    std::stable_sort(rows.begin(),rows.end(),[](const auto& a,const auto& b){return a.app<b.app;});
    return rows;
}
bool sameNotices(const std::vector<Notice>& a,const std::vector<Notice>& b) {
    return std::equal(a.begin(),a.end(),b.begin(),b.end(),[](const Notice& x,const Notice& y){
        return x.id==y.id&&x.time==y.time&&x.app==y.app&&x.title==y.title&&x.body==y.body&&x.source==y.source;});
}
int noticeSelection(const std::vector<Notice>& rows,bool refresh,bool listShown,const std::optional<NoticeKey>& previous) {
    if(!refresh)return rows.empty()?-1:0;
    for(size_t i=0;listShown&&previous&&i<rows.size();++i)
        if(rows[i].id==previous->first&&rows[i].time==previous->second)return static_cast<int>(i);
    return -1;
}
int noticeNeighbour(int at,int count) {
    return at<0?-1:at+1<count?at+1:std::max(0,at-1);
}
bool noticeDismissRepeated(std::optional<std::uint64_t> previous,std::uint64_t now,std::uint32_t doubleClickTime) {
    return previous&&now-*previous<doubleClickTime;
}
}
