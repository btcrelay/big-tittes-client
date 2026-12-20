#include "engine/sdk/world/Hit.hpp"

#include "engine/abi/Call.hpp"
#include "engine/memory/Access.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/actor/Local.hpp"

namespace bigtittes::engine::sdk::world {
namespace {

constexpr std::uintptr_t kGetHitResult = layout::Hit::GetHitResult;
constexpr std::uintptr_t kHitType = layout::Hit::HitType;
constexpr std::uintptr_t kHitFace = layout::Hit::HitFace;
constexpr std::uintptr_t kHitBlock = layout::Hit::HitBlock;
constexpr std::uintptr_t kHitPoint = layout::Hit::HitPoint;

}

bool hit_result(LocalPlayer player, Hit& out) {
    out = {};
    const auto level = actor::level_of(player);
    std::uintptr_t table = 0;
    std::uintptr_t getter = 0;
    if (!level || !entity::read_bytes(level.address(), &table, sizeof(table)) || table == 0 ||
        !entity::read_bytes(table + kGetHitResult, &getter, sizeof(getter)) || !memory::in_image(getter)) {
        return false;
    }
    // Level::getHitResult just returns a member pointer on both targets, so call it instead of decoding its bytes
    const std::uintptr_t result = reinterpret_cast<std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t)>(getter)(level.address());
    if (result == 0) {
        return false;
    }
    std::int32_t type = 0;
    std::int32_t face = 0;
    std::int32_t position[3]{};
    float point[3]{};
    if (!entity::read_bytes(result + kHitType, &type, sizeof(type)) ||
        !entity::read_bytes(result + kHitFace, &face, sizeof(face)) ||
        !entity::read_bytes(result + kHitBlock, position, sizeof(position)) ||
        !entity::read_floats(result + kHitPoint, point, 3)) {
        return false;
    }
    out.block = face >= 0 && face <= 5 && (position[0] != 0 || position[1] != 0 || position[2] != 0);
    out.face = face;
    out.x = position[0];
    out.y = position[1];
    out.z = position[2];
    for (int axis = 0; axis < 3; ++axis) {
        out.point[axis] = point[axis];
    }
    return true;
}

}
