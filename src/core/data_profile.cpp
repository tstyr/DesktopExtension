#include "core/data_profile.h"

#include <algorithm>

namespace dx {
namespace {
DataProfile activeProfile = DataProfile::product;
}

std::optional<DataProfile> takeDataProfile(std::vector<std::wstring>& arguments) {
    const auto option = std::find(arguments.begin(), arguments.end(), developmentProfileOption);
    if (option == arguments.end()) return DataProfile::product;
    if (option != arguments.begin() ||
        std::find(option + 1, arguments.end(), developmentProfileOption) != arguments.end()) return std::nullopt;
    arguments.erase(option);
    return DataProfile::development;
}

std::filesystem::path profileDirectory(const std::filesystem::path& localAppData, DataProfile profile) {
    if (localAppData.empty()) return {};
    return localAppData / (profile == DataProfile::development ? L"DesktopExtension.Dev" : L"DesktopExtension");
}

void setDataProfile(DataProfile profile) {
    activeProfile = profile;
}

DataProfile dataProfile() {
    return activeProfile;
}

}
