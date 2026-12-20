#include "platform/Paths.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace bigtittes::platform::paths {

std::filesystem::path game_data() {
    wchar_t module[MAX_PATH]{};
    if (GetModuleFileNameW(nullptr, module, MAX_PATH) == 0) {
        return {};
    }
    return std::filesystem::path(module).parent_path() / "data";
}

std::filesystem::path user_data() {
    wchar_t buffer[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return {};
    return std::filesystem::path(buffer) / L"BigTittes";
}

}
