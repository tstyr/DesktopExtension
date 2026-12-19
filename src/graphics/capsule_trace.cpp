#include "graphics/capsule_trace.h"

#include <locale>
#include <sstream>

namespace dx::ui {

void CapsuleTrace::begin(std::uint64_t uptimeMs) {
    started_ = uptimeMs;
    count_ = total_ = 0;
    active_ = true;
}

CapsuleFrameSample* CapsuleTrace::beginFrame(double elapsedMs) {
    if (!active_) return nullptr;
    ++total_;
    if (count_ == frames_.size()) return nullptr;
    auto& frame = frames_[count_++];
    frame = {elapsedMs, 0, 0, 0};
    return &frame;
}

CapsuleFrameSample* CapsuleTrace::currentFrame() {
    return active_ && count_ && count_ == total_ ? &frames_[count_ - 1] : nullptr;
}

std::wstring CapsuleTrace::finish(std::uint64_t uptimeMs, std::wstring_view reason, std::wstring_view surface) {
    if (!active_) return {};
    active_ = false;
    std::wostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::fixed;
    stream.precision(3);
    stream << L"CapsuleTrace,start," << started_ << L'\n';
    for (std::size_t i = 0; i < count_; ++i) {
        const auto& frame = frames_[i];
        stream << L"CapsuleTrace,frame," << frame.elapsedMs << L',' << frame.layoutMs
            << L',' << frame.surfaceMs << L',' << frame.paintMs << L'\n';
    }
    stream << L"CapsuleTrace,end," << uptimeMs << L',' << reason << L',' << total_ << L',' << count_;
    if (!surface.empty()) stream << L',' << surface;
    return stream.str();
}

}
