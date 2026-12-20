#include "engine/hook/Manager.hpp"
#include "engine/memory/Access.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/reach/Reach.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Players.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace bigtittes::engine::hook::impl::reach {
namespace {

constexpr std::uint8_t kJe = 0x74;
constexpr std::uint8_t kMinss[] = {0xF3, 0x0F, 0x5D, 0x3D};
constexpr std::uint8_t kNops[] = {0x90, 0x90};
constexpr float kCreativeDistance = 7.0F;
constexpr std::uint32_t kWasInWater = sdk::entity::type_hash("WasInWaterFlagComponent");
using namespace sdk::entity::component;
constexpr float kVerticalTolerance = 0.2F;
constexpr float kAimCone = 0.9F;
constexpr float kDegrees = logic::kRadiansPerDegree;
constexpr std::size_t kPatchSize = 10;
// 26.60: movss xmm7, [rip+survival]; jmp +8; movss xmm7, [rip+creative], both re-pointed at our distance
constexpr std::uint8_t kMovssLoad[] = {0xF3, 0x0F, 0x10, 0x3D};
constexpr std::size_t kLoadsSize = 18;
constexpr bool kLoadPatch = offsets::Reach::DistanceLoad != 0;
constexpr std::uintptr_t kRel32Limit = 0x7FE00000;

void write_code(void* address, const void* bytes, std::size_t size) {
    memory::write_code(reinterpret_cast<std::uintptr_t>(address), bytes, size);
}

bool fits_rel32(const void* target, const std::uint8_t* next_instruction) {
    const auto delta = reinterpret_cast<std::intptr_t>(target) - reinterpret_cast<std::intptr_t>(next_instruction);
    return delta >= std::numeric_limits<std::int32_t>::min() && delta <= std::numeric_limits<std::int32_t>::max();
}

void* allocate_near(const std::uint8_t* site) {
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const std::uintptr_t granularity = info.dwAllocationGranularity != 0 ? info.dwAllocationGranularity : 0x10000;
    const auto origin = reinterpret_cast<std::uintptr_t>(site);

    for (std::uintptr_t distance = granularity; distance < kRel32Limit; distance += granularity) {
        for (const std::uintptr_t candidate : {origin > distance ? origin - distance : 0, origin + distance}) {
            auto* address = reinterpret_cast<void*>(candidate & ~(granularity - 1));
            MEMORY_BASIC_INFORMATION region{};
            if (address == nullptr || VirtualQuery(address, &region, sizeof(region)) == 0 || region.State != MEM_FREE) {
                continue;
            }
            void* page = VirtualAlloc(address, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (page != nullptr && fits_rel32(page, site + kPatchSize)) {
                return page;
            }
            if (page != nullptr) {
                VirtualFree(page, 0, MEM_RELEASE);
            }
        }
    }
    return nullptr;
}

struct Patch {
    std::uint8_t* site = nullptr;
    volatile float* distance = nullptr;
    std::array<std::uint8_t, kLoadsSize> original{};
    std::size_t size = kPatchSize;

    void restore() {
        if (site != nullptr) {
            write_code(site, original.data(), size);
            VirtualFree(const_cast<float*>(distance), 0, MEM_RELEASE);
            site = nullptr;
        }
    }

    ~Patch() {
        restore();
    }
};

Patch patch;

bool level_with_target(sdk::Actor player) {
    auto* reach = client::feature::Manager::instance().find<client::feature::impl::combat::Reach>();
    if (reach == nullptr || !reach->vertical_check()) {
        return true;
    }
    float position[3]{};
    float rotation[2]{};
    const std::uintptr_t state = sdk::entity::find_component(player, kStateVector, kStateVectorSize);
    const std::uintptr_t turn = sdk::entity::find_component(player, kActorRotation, kActorRotationSize);
    if (!sdk::entity::read_floats(state, position, 3) || !sdk::entity::read_floats(turn, rotation, 2)) {
        return true;
    }
    const float pitch = rotation[0] * kDegrees;
    const float yaw = rotation[1] * kDegrees;
    const float look[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const float range = static_cast<float>(reach->maximum_range()) + 1.0F;

    std::array<sdk::actor::Seen, sdk::actor::max_seen_players> seen{};
    const std::size_t count = sdk::actor::seen_players(seen);
    float best = kAimCone;
    const sdk::actor::Seen* target = nullptr;
    for (std::size_t index = 0; index < count; ++index) {
        const float to[3]{seen[index].x - position[0], seen[index].y - position[1], seen[index].z - position[2]};
        const float length = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
        if (length <= 0.001F || length > range) {
            continue;
        }
        const float alignment = (to[0] * look[0] + to[1] * look[1] + to[2] * look[2]) / length;
        if (alignment > best) {
            best = alignment;
            target = &seen[index];
        }
    }
    return target == nullptr || std::abs(target->y - position[1]) <= kVerticalTolerance;
}

client::feature::impl::combat::Reach::Conditions player_conditions() {
    client::feature::impl::combat::Reach::Conditions conditions;
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (player == 0) {
        return conditions;
    }
    conditions.sprinting = sdk::actor::has_flag(sdk::Actor::from_address(player), sdk::actor::flag::sprinting);
    conditions.in_water = sdk::entity::has_component(sdk::Actor::from_address(player), kWasInWater);
    conditions.level_with_target = level_with_target(sdk::Actor::from_address(player));
    return conditions;
}

void install_loads() {
    auto* site = memory::resolve<std::uint8_t>(offsets::Reach::DistanceLoad);
    if (site == nullptr || std::memcmp(site, kMovssLoad, sizeof(kMovssLoad)) != 0 || site[8] != 0xEB ||
        std::memcmp(site + 10, kMovssLoad, sizeof(kMovssLoad)) != 0) {
        return;
    }
    auto* page = static_cast<float*>(allocate_near(site));
    if (page == nullptr) {
        return;
    }
    *page = kCreativeDistance;
    std::memcpy(patch.original.data(), site, kLoadsSize);
    patch.size = kLoadsSize;
    patch.site = site;
    patch.distance = page;
}

void install() {
    if (patch.site != nullptr) {
        return;
    }
    if constexpr (kLoadPatch) {
        install_loads();
        return;
    }
    auto* site = memory::resolve<std::uint8_t>(offsets::Reach::Minss);
    if (site == nullptr || site[0] != kJe || std::memcmp(site + 2, kMinss, sizeof(kMinss)) != 0) {
        return;
    }
    auto* page = static_cast<float*>(allocate_near(site));
    if (page == nullptr) {
        return;
    }

    *page = kCreativeDistance;
    std::memcpy(patch.original.data(), site, kPatchSize);
    patch.site = site;
    patch.distance = page;

    const auto operand = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(page) -
                                                   reinterpret_cast<std::intptr_t>(site + kPatchSize));
    write_code(site + 6, &operand, sizeof(operand));
}

void tick() {
    if (patch.site == nullptr) {
        return;
    }
    auto* reach = client::feature::Manager::instance().find<client::feature::impl::combat::Reach>();
    const bool enabled = reach != nullptr && reach->is_enabled();

    *patch.distance = enabled ? static_cast<float>(reach->reach_distance(player_conditions())) : kCreativeDistance;
    if constexpr (kLoadPatch) {
        for (const std::size_t load : {std::size_t{0}, std::size_t{10}}) {
            std::int32_t operand{};
            std::memcpy(&operand, &patch.original[load + 4], sizeof(operand));
            if (enabled) {
                operand = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(patch.distance) -
                                                    reinterpret_cast<std::intptr_t>(patch.site + load + 8));
            }
            if (std::memcmp(patch.site + load + 4, &operand, sizeof(operand)) != 0) {
                write_code(patch.site + load + 4, &operand, sizeof(operand));
            }
        }
        return;
    }
    const std::uint8_t* wanted = enabled ? kNops : patch.original.data();
    if (std::memcmp(patch.site, wanted, sizeof(kNops)) != 0) {
        write_code(patch.site, wanted, sizeof(kNops));
    }
    if (patch.site[4] != patch.original[4]) {
        write_code(patch.site + 4, &patch.original[4], 1);
    }
}

void remove() {
    patch.restore();
}

}

const Registration registration{install, tick, remove};

}
