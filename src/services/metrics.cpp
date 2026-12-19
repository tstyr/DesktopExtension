#include "services/metrics.h"
#include "core/common.h"

namespace dx {
void Metrics::sample() {
    auto count = [](FILETIME value) { return (static_cast<unsigned long long>(value.dwHighDateTime) << 32) | value.dwLowDateTime; };
    FILETIME idle{}, kernel{}, user{};
    if (GetSystemTimes(&idle, &kernel, &user)) {
        auto currentIdle = count(idle), currentWork = count(kernel) + count(user);
        if (work_ && currentWork > work_ && currentIdle >= idle_)
            cpu = static_cast<int>(100 - std::min(100ULL, 100ULL * (currentIdle - idle_) / (currentWork - work_)));
        idle_ = currentIdle; work_ = currentWork;
        if (cpu >= 0) { history.push_back(cpu); if (history.size() > 90) history.pop_front(); }
    }
    MEMORYSTATUSEX memory{sizeof(memory)};
    if (GlobalMemoryStatusEx(&memory)) ram = static_cast<int>(memory.dwMemoryLoad);
}
}
