#pragma once

#include <cstdint>
#include <span>

namespace dx {
// Remove the original Explorer background from a crop with a verified uniform surround.
void recoverTrayAlpha(std::span<std::uint32_t> pixels,std::uint32_t background);
}
