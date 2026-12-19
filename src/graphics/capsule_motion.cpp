#include "graphics/capsule_motion.h"

#include <cmath>

namespace dx::ui {

void CapsuleMotion::retarget(int width, int durationMs, bool animate) {
    from_ = current_;
    target_ = width;
    durationMs_ = durationMs;
    elapsedMs_ = 0;
    active_ = animate && durationMs_ > 0 && current_ > 0 && from_ != target_;
    if (!active_) current_ = target_;
}

bool CapsuleMotion::advance(double elapsedMs) {
    if (!active_) return false;
    // Keep the last width when a timestamp is invalid or out of order.
    if (elapsedMs > elapsedMs_) elapsedMs_ = elapsedMs;
    if (elapsedMs_ >= durationMs_) {
        current_ = target_;
        active_ = false;
        return true;
    }
    const double progress = ease(elapsedMs_ / durationMs_);
    current_ = static_cast<int>(std::lround(std::lerp(static_cast<double>(from_), static_cast<double>(target_), progress)));
    return true;
}

}
