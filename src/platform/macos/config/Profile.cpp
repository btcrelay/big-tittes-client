#include "platform/config/File.hpp"

#include "platform/macos/Wine.hpp"

namespace bigtittes::platform::config {

std::filesystem::path profile_path() {
    std::filesystem::path local;
    std::error_code error;
    for (const auto& user : std::filesystem::directory_iterator(macos::wine::prefix() / "drive_c/users", error)) {
        const auto candidate = user.path() / "AppData/Local";
        if (user.path().filename() == "Public" || !std::filesystem::is_directory(candidate, error)) {
            continue;
        }
        if (std::filesystem::is_regular_file(candidate / "BigTittes/profiles/default.cfg", error)) {
            local = candidate;
            break;
        }
        if (local.empty()) {
            local = candidate;
        }
    }
    if (local.empty()) {
        const char* home = std::getenv("HOME");
        local = std::filesystem::path(home != nullptr ? home : "") / "Library/Application Support";
    }

    const auto root = local / "BigTittes" / "profiles";
    std::filesystem::create_directories(root, error);
    return root / "default.cfg";
}

}
