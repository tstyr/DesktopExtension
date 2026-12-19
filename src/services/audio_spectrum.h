#pragma once
#include "core/common.h"
#include <atomic>
#include <thread>

namespace dx {
using SpectrumLevels = std::array<unsigned,5>;

class AudioSpectrum {
public:
    ~AudioSpectrum();
    void setEnabled(bool enabled);
    SpectrumLevels levels() const;

private:
    void read(std::stop_token stop);
    HANDLE wake_{};
    std::atomic<bool> enabled_{};
    std::atomic<unsigned> levels_{};
    std::jthread worker_;
};
}
