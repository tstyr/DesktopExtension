#pragma once
#include <deque>

namespace dx {
struct Metrics {
    int cpu{-1}, ram{-1};
    std::deque<int> history;
    void sample();
private:
    unsigned long long idle_{}, work_{};
};
}
