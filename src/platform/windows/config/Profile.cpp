#include "platform/config/File.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace bigtittes::platform::config {

std::filesystem::path profile_path() {
    wchar_t buffer[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
    std::filesystem::path root =
        length > 0 && length < MAX_PATH ? std::filesystem::path(buffer) : std::filesystem::temp_directory_path();
    root /= L"BigTittes";
    root /= L"profiles";

    std::error_code error;
    std::filesystem::create_directories(root, error);
    return root / L"default.cfg";
}

}
