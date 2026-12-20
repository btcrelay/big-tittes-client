#pragma once

#include <libproc.h>
#include <sys/sysctl.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::platform::macos::wine {

namespace detail {

// WINEPREFIX from a running wineserver's environment (KERN_PROCARGS2 carries argv then envp)
[[nodiscard]] inline std::filesystem::path live_prefix() {
    std::vector<pid_t> pids(static_cast<std::size_t>(proc_listallpids(nullptr, 0)) + 64);
    const int count = proc_listallpids(pids.data(), static_cast<int>(pids.size() * sizeof(pid_t)));
    pids.resize(count > 0 ? static_cast<std::size_t>(count) : 0);
    std::array<char, PROC_PIDPATHINFO_MAXSIZE> path{};
    for (const pid_t pid : pids) {
        if (pid <= 0 || proc_pidpath(pid, path.data(), path.size()) <= 0 ||
            !std::string_view(path.data()).ends_with("/bin/wineserver")) {
            continue;
        }
        int mib[3] = {CTL_KERN, KERN_PROCARGS2, pid};
        std::size_t size = 0;
        if (sysctl(mib, 3, nullptr, &size, nullptr, 0) != 0 || size <= sizeof(int)) {
            continue;
        }
        std::string buffer(size, '\0');
        if (sysctl(mib, 3, buffer.data(), &size, nullptr, 0) != 0) {
            continue;
        }
        buffer.resize(size);
        constexpr std::string_view key = "WINEPREFIX=";
        for (std::size_t at = buffer.find(key); at != std::string::npos; at = buffer.find(key, at + 1)) {
            if (at == 0 || buffer[at - 1] == '\0') {
                return buffer.substr(at + key.size(), buffer.find('\0', at) - at - key.size());
            }
        }
    }
    return {};
}

}

// the bottle the game runs in: BIGTITTES_WINEPREFIX, else the live wineserver's, else the most recently used one
// (blockintosh moved from gamehub-x64 to mcsoda-x64, so don't pin a name)
[[nodiscard]] inline std::filesystem::path prefix() {
    if (const char* custom = std::getenv("BIGTITTES_WINEPREFIX"); custom != nullptr && *custom != '\0') {
        return custom;
    }
    if (auto live = detail::live_prefix(); !live.empty()) {
        return live;
    }
    const char* home = std::getenv("HOME");
    const auto root = std::filesystem::path(home != nullptr ? home : "") /
        "Library/Application Support/BedrockOnMacOS/default/prefixes";
    std::filesystem::path newest = root / "gamehub-x64";
    std::filesystem::file_time_type newest_time{};
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator(root, error)) {
        const auto system = entry.path() / "system.reg";
        const auto time = std::filesystem::last_write_time(system, error);
        if (!error && time > newest_time) {
            newest_time = time;
            newest = entry.path();
        }
    }
    return newest;
}

}
