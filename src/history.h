#pragma once
#include "services.h"

namespace dx {
struct NoticeHistory {
    std::deque<Notice> entries;
    std::vector<std::pair<unsigned,long long>> ignored;
    bool load();
    bool save() const;
    bool accept(const Notice& notice) const;
    void remove(unsigned id,long long time);
    void prune();
    static void eraseFile();
};
}
