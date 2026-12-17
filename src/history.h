#pragma once
#include "services.h"

namespace dx {
struct NoticeHistory {
    std::deque<Notice> entries;
    std::vector<std::pair<unsigned,long long>> ignored;
    bool load();
    bool save() const;
    bool accept(const Notice& notice) const;
    void remove(const std::vector<NoticeKey>& keys);
    void prune();
    static void eraseFile();
};
}
