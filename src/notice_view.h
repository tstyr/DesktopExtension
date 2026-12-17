#pragma once
#include "services.h"

namespace dx {
// What the notification panel shows: the enable button, the access buttons or the list.
enum class NoticeMode { off, blocked, list };
NoticeMode noticeMode(const ServiceSnapshot& snapshot);
// List rows in display order; empty unless the mode is list.
std::vector<Notice> noticeRows(const ServiceSnapshot& snapshot,bool history);
bool sameNotices(const std::vector<Notice>& a,const std::vector<Notice>& b);
// Row to select after filling the list. A refresh keeps the previously selected notice and otherwise
// selects nothing, so that close/remove never reaches a notice the user did not pick.
int noticeSelection(const std::vector<Notice>& rows,bool refresh,const std::optional<NoticeKey>& previous);
}
