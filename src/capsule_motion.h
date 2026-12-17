#pragma once

#include <algorithm>

namespace dx::ui {

constexpr double ease(double progress) {
    const double inverse = 1.0 - std::clamp(progress, 0.0, 1.0);
    return 1.0 - inverse * inverse * inverse;
}

struct CapsulePose {
    int width{}, height{};
    float media{};
    bool operator==(const CapsulePose&) const = default;
};

class CapsuleMotion {
public:
    // Retarget from the last pose sent to the UI. The caller supplies time since
    // this retarget, so skipped frames do not stretch the transition.
    void retarget(CapsulePose target, int durationMs, bool animate);
    bool advance(double elapsedMs);
    bool active() const { return active_; }
    const CapsulePose& current() const { return current_; }
    const CapsulePose& target() const { return target_; }

private:
    CapsulePose from_, current_, target_;
    int durationMs_{};
    double elapsedMs_{};
    bool active_{};
};

}
