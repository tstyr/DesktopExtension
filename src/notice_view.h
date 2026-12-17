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
// selects nothing, so that a refresh never moves close/remove onto another notice. That includes a refresh
// without a list shown before (listShown), which replaces the enable or access buttons.
int noticeSelection(const std::vector<Notice>& rows,bool refresh,bool listShown,const std::optional<NoticeKey>& previous);
// Row to select when the user closes or removes row `at`, picked while that row is still listed: the next
// one, else the previous one, so that after the refresh the selection stays at the same position.
int noticeNeighbour(int at,int count);
}
