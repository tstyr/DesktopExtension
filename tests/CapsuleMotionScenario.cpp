#include "../src/capsule_motion.h"
#include "../src/capsule_trace.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
using namespace dx::ui;
constexpr CapsulePose folded{300, 38, 0};
constexpr CapsulePose open{446, 211, 1};

void require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

void checkRefreshRate(int hz) {
    CapsuleMotion motion;
    motion.retarget(folded, 245, true);
    require(!motion.active() && motion.current() == folded, "first layout should be immediate");
    motion.retarget(open, 245, true);
    require(motion.advance(0) && motion.current() == folded, "start at the existing pose");

    const double period = 1000.0 / hz;
    const auto lastFrame = static_cast<int>(std::ceil(245 / period));
    for (int frame = 1; frame <= lastFrame; ++frame) {
        const auto before = motion.current();
        require(motion.advance(frame * period), "must accept frames up to the terminal pose");
        require(motion.current().width >= before.width && motion.current().width <= open.width &&
            motion.current().height >= before.height && motion.current().height <= open.height &&
            motion.current().media >= before.media && motion.current().media <= open.media,
            "motion must be monotonic and bounded");
        require(motion.active() == (frame < lastFrame), "elapsed time must decide when motion ends");
    }
    require(motion.current() == open && !motion.advance(500), "terminal pose must stop further updates");
}

void checkRetargets() {
    CapsuleMotion motion;
    motion.retarget(folded, 245, false);
    motion.retarget(open, 245, true);
    motion.advance(40);
    const auto partial = motion.current();
    motion.advance(std::numeric_limits<double>::quiet_NaN());
    motion.advance(-100);
    motion.advance(20);
    require(motion.current() == partial, "invalid or out-of-order timestamps must not rewind");

    // Skip several frame deadlines and compare at the same elapsed time.
    motion.advance(110);
    CapsuleMotion reference;
    reference.retarget(folded, 245, false);
    reference.retarget(open, 245, true);
    reference.advance(110);
    require(motion.current() == reference.current(), "dropped frames must not change the sampled pose");

    for (int toggle = 0; toggle < 24; ++toggle) {
        const auto prior = motion.current();
        const auto target = toggle % 2 == 0 ? folded : open;
        motion.retarget(target, toggle % 2 == 0 ? 194 : 245, true);
        motion.advance(0);
        require(motion.current() == prior, "rapid retargeting must preserve the last pose");
        motion.advance(8);
        require((motion.current().height-prior.height)*(target.height-prior.height) >= 0,
            "reversal must head towards the new target");
    }
    motion.advance(std::numeric_limits<double>::max());
    require(motion.current() == open && !motion.active(), "large elapsed time must settle exactly");

    motion.retarget(folded, 194, true);
    motion.advance(18);
    motion.retarget(folded, 194, false);
    require(motion.current() == folded && !motion.advance(20), "reduced motion must snap and stop");
    motion.retarget(open, 0, true);
    require(!motion.active() && motion.current() == open, "invalid duration must settle safely");
}

void checkTrace() {
    CapsuleTrace trace;
    require(!trace.beginFrame(0) && trace.finish(0, L"settled").empty(), "inactive trace must produce no data");
    trace.begin(1000);
    auto* first = trace.beginFrame(12.25);
    require(first && trace.currentFrame() == first, "paint must attach to the current sampled update");
    first->paintMs = 0.5;
    for (int frame = 1; frame < 256; ++frame) require(trace.beginFrame(frame + 12) != nullptr, "trace capacity");
    require(!trace.beginFrame(1000) && !trace.currentFrame(), "overflow must not overwrite recorded frames");
    const auto log = trace.finish(2200, L"retargeted");
    require(log.find(L"CapsuleTrace,start,1000\n") == 0 &&
        log.find(L"CapsuleTrace,frame,12.250,0.000,0.000,0.500") != std::wstring::npos &&
        log.ends_with(L"CapsuleTrace,end,2200,retargeted,257,256"), "bounded trace output and sample count");
    require(trace.finish(2300, L"settled").empty(), "finished trace must not emit twice");
}
}

int main() {
    for (const int hz : {60, 120, 144, 240}) checkRefreshRate(hz);
    checkRetargets();
    checkTrace();
}
