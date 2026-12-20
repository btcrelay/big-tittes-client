#include "engine/memory/Image.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <string>

namespace bigtittes::engine::memory {

std::uintptr_t base_address() {
    return reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
}

std::uintptr_t find_image_base(std::string_view image_name) {
    const std::string owned(image_name);
    return reinterpret_cast<std::uintptr_t>(GetModuleHandleA(owned.c_str()));
}

}
