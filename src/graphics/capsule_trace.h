#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace dx::ui {

struct CapsuleFrameSample {
    double elapsedMs{}, layoutMs{}, surfaceMs{}, paintMs{};
};

class CapsuleTrace {
public:
    using Clock = std::chrono::steady_clock;
    static double milliseconds(Clock::duration duration) {
        return std::chrono::duration<double, std::milli>(duration).count();
    }

    void begin(std::uint64_t uptimeMs);
    CapsuleFrameSample* beginFrame(double elapsedMs);
    CapsuleFrameSample* currentFrame();
    std::wstring finish(std::uint64_t uptimeMs, std::wstring_view reason, std::wstring_view surface = {});

private:
    std::array<CapsuleFrameSample, 256> frames_{};
    std::uint64_t started_{};
    std::size_t count_{}, total_{};
    bool active_{};
};

}
