#include "capsule_motion.h"

#include <cmath>

namespace dx::ui {

void CapsuleMotion::retarget(CapsulePose target, int durationMs, bool animate) {
    from_ = current_;
    target_ = target;
    durationMs_ = durationMs;
    elapsedMs_ = 0;
    active_ = animate && durationMs_ > 0 && current_.width > 0 && from_ != target_;
    if (!active_) current_ = target_;
}

bool CapsuleMotion::advance(double elapsedMs) {
    if (!active_) return false;
    // An invalid or backwards clock sample must not move a pose backwards.
    if (elapsedMs > elapsedMs_) elapsedMs_ = elapsedMs;
    if (elapsedMs_ >= durationMs_) {
        current_ = target_;
        active_ = false;
        return true;
    }
    const double progress = ease(elapsedMs_ / durationMs_);
    current_ = {
        static_cast<int>(std::lround(std::lerp(static_cast<double>(from_.width), static_cast<double>(target_.width), progress))),
        static_cast<int>(std::lround(std::lerp(static_cast<double>(from_.height), static_cast<double>(target_.height), progress))),
        std::lerp(from_.media, target_.media, static_cast<float>(progress))
    };
    return true;
}

}
