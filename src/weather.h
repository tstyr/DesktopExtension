#pragma once
#include "common.h"
#include <memory>

namespace dx {
struct Forecast {
    std::wstring place, current, daily, hourly, updated;
    bool stale{}, busy{};
};
class Weather {
public:
    struct Data;
    explicit Weather(HWND owner);
    ~Weather();
    void update(const std::wstring& city, bool force = false);
    Forecast values() const;
private:
    std::shared_ptr<Data> data_;
};
}
