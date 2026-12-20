#include "engine/sdk/Options.hpp"

#include "engine/abi/Call.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <atomic>
#include <cmath>

namespace bigtittes::engine::sdk::options {
namespace {

// 26.52 option ids: gfx_field_of_view registers as 0x2F, range 30 to 110; game_thirdperson (0 first person, 1 behind,
// 2 in front) is 3, what Options::getPerspective reads
constexpr int kFieldOfView = 0x2F;
constexpr int kPerspective = 3;
constexpr float kDefaultFieldOfView = 60.0F;
constexpr int kMaxOverrides = 8;

std::atomic<std::uintptr_t> current{0};

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return entity::read_bytes(address, &value, sizeof(value));
}

// the option object holding the live value, past any overrides
std::uintptr_t option_at(std::uintptr_t options, int id) {
    std::uintptr_t table = 0;
    std::uintptr_t lookup = 0;
    if (layout::Options::LookupSlot == 0 || options == 0 || !read(options, table) ||
        !read(table + layout::Options::LookupSlot, lookup) || lookup == 0) {
        return 0;
    }
    std::uintptr_t option = 0;
    if constexpr (layout::Options::LookupReturnsOption) {
        option = reinterpret_cast<std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, int)>(lookup)(options, id);
    } else {
        using Lookup = std::uintptr_t*(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uintptr_t*, int);
        reinterpret_cast<Lookup>(lookup)(options, &option, id);
    }
    for (int depth = 0; depth < kMaxOverrides && option != 0; ++depth) {
        std::uintptr_t owner = 0;
        std::uintptr_t next = 0;
        if (!read(option + layout::Options::OverrideOwner, owner) || owner == 0 ||
            !read(owner + layout::Options::OverrideNext, next) || next == 0) {
            break;
        }
        option = next;
    }
    return option;
}

bool read_float(std::uintptr_t options, int id, float& out) {
    const std::uintptr_t option = option_at(options, id);
    return option != 0 && read(option + layout::Options::FloatValue, out) && std::isfinite(out);
}

}

void note(std::uintptr_t options) {
    current.store(options, std::memory_order_relaxed);
}

float field_of_view() {
    float value = 0.0F;
    return read_float(current.load(std::memory_order_relaxed), kFieldOfView, value) && value >= 1.0F && value <= 179.0F
        ? value
        : kDefaultFieldOfView;
}

void set_field_of_view(float degrees) {
    const std::uintptr_t option = option_at(current.load(std::memory_order_relaxed), kFieldOfView);
    if (option != 0 && std::isfinite(degrees)) {
        entity::write_bytes(option + layout::Options::FloatValue, &degrees, sizeof(degrees));
    }
}

int perspective() {
    std::int32_t value = -1;
    const std::uintptr_t option = option_at(current.load(std::memory_order_relaxed), kPerspective);
    return option != 0 && read(option + layout::Options::FloatValue, value) ? value : -1;
}

void set_perspective(int value) {
    const std::uintptr_t option = option_at(current.load(std::memory_order_relaxed), kPerspective);
    const std::int32_t wanted = value;
    if (option != 0) {
        entity::write_bytes(option + layout::Options::FloatValue, &wanted, sizeof(wanted));
    }
}

}
