#pragma once
#include "common.h"
#include <memory>
#include <optional>

namespace dx {
struct WeatherReading {
    std::optional<int> temperature, code, rain;
    bool daylight{true};
};
struct HourlyWeather {
    std::wstring time;
    WeatherReading reading;
};
struct DailyWeather {
    std::wstring date;
    std::optional<int> high, low, code, rain;
};
struct Forecast {
    std::wstring place, current, updated;
    WeatherReading observation;
    std::vector<HourlyWeather> hours;
    std::vector<DailyWeather> days;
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
