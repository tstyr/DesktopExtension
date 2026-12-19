#pragma once
#include "services/services.h"

namespace dx {
struct NoticeHistory {
    std::deque<Notice> entries;
    std::vector<std::pair<unsigned,long long>> ignored;
    bool unreadable{}; // load() found a file it could not read.
    static fs::path location();
    bool load(const fs::path& file=location());
    bool save(const fs::path& file=location());
    bool accept(const Notice& notice) const;
    void remove(const std::vector<NoticeKey>& keys);
    void prune();
    static void eraseFile(const fs::path& file=location());
};
}
