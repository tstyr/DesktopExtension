#pragma once
#include "core/data_profile.h"
#include <string_view>

namespace dx {
const std::filesystem::path& profileDataPath(DataProfile profile);
std::filesystem::path dataPath();
bool atomicWrite(const std::filesystem::path& path, const std::string& bytes, bool backup = false);
void log(std::wstring_view message);
}
