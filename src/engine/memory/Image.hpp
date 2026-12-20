#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace bigtittes::engine::memory {

[[nodiscard]] std::uintptr_t base_address();
[[nodiscard]] std::uintptr_t find_image_base(std::string_view image_name);

// offset 0 means "not found for this target", see Binaries/<ver>/<target>/offsets
inline constexpr std::uintptr_t kMissing = 0;

// a hook site whose bytes differ from the build the offsets came from: every address inside it resolves to nothing,
// so whatever would hook it doesn't install. only called before the hooks go in
void distrust(std::uintptr_t offset, std::size_t size);
[[nodiscard]] bool trusted(std::uintptr_t offset);

template <typename T = void>
[[nodiscard]] T* resolve(std::uintptr_t offset) {
    const std::uintptr_t base = base_address();
    return base == 0 || offset == kMissing || !trusted(offset) ? nullptr : reinterpret_cast<T*>(base + offset);
}

}
