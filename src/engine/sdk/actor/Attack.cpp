#include "engine/sdk/actor/Attack.hpp"

#include "engine/abi/Call.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/entity/Lookup.hpp"

namespace bigtittes::engine::sdk::actor {
namespace {

thread_local bool direct = false;

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return entity::read_bytes(address, &value, sizeof(value));
}

}

bool attack(Actor player, Actor target, const float* position) {
    std::uintptr_t game_mode = 0;
    std::uintptr_t table = 0;
    std::uintptr_t function = 0;
    if (!player || !target || !read(player.address() + layout::GameMode::PlayerGameMode, game_mode) || game_mode == 0 ||
        !read(game_mode, table) || !read(table + layout::GameMode::AttackSlot, function) || function == 0) {
        return false;
    }
    direct = true;
    const bool landed = reinterpret_cast<bool(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uintptr_t, const float*)>(
        function)(game_mode, target.address(), position);
    direct = false;
    return landed;
}

void swing(Actor player) {
    std::uintptr_t table = 0;
    std::uintptr_t function = 0;
    if (player && read(player.address(), table) && read(table + layout::GameMode::PlayerSwingSlot, function) &&
        function != 0) {
        reinterpret_cast<void(BIGTITTES_GAME_CALL*)(std::uintptr_t, bool)>(function)(player.address(), false);
    }
}

bool attacking_directly() {
    return direct;
}

}
