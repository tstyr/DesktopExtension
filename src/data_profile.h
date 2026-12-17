#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace dx {

enum class DataProfile { product, development };
inline constexpr wchar_t developmentProfileOption[] = L"--dev-profile";

// This switch is a prefix for a launch or standalone command.
std::optional<DataProfile> takeDataProfile(std::vector<std::wstring>& arguments);
std::filesystem::path profileDirectory(const std::filesystem::path& localAppData, DataProfile profile);

// Select once at process entry, before startup can create workers or log.
void setDataProfile(DataProfile profile);
DataProfile dataProfile();

}
