#include "engine/memory/Image.hpp"

#include <utility>
#include <vector>

namespace bigtittes::engine::memory {
namespace {

// written once before any hook installs, only read after
std::vector<std::pair<std::uintptr_t, std::uintptr_t>> distrusted;

}

void distrust(std::uintptr_t offset, std::size_t size) {
    distrusted.emplace_back(offset, offset + size);
}

bool trusted(std::uintptr_t offset) {
    for (const auto& [begin, end] : distrusted) {
        if (offset >= begin && offset < end) {
            return false;
        }
    }
    return true;
}

}
