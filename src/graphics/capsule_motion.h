#pragma once

#include <algorithm>

namespace dx::ui {

constexpr double ease(double progress) {
    const double inverse = 1.0 - std::clamp(progress, 0.0, 1.0);
    return 1.0 - inverse * inverse * inverse;
}

class CapsuleMotion {
public:
    // Retarget from the last width sent to the UI. The caller supplies time since
    // this retarget, so skipped frames do not stretch the transition.
    void retarget(int width, int durationMs, bool animate);
    bool advance(double elapsedMs);
    bool active() const { return active_; }
    int currentWidth() const { return current_; }
    int targetWidth() const { return target_; }

private:
    int from_{}, current_{}, target_{}, durationMs_{};
    double elapsedMs_{};
    bool active_{};
};

}
