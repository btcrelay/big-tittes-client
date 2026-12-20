#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/movement/fly/Fly.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/sdk/world/Session.hpp"
#include "rendering/ui/Notification.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>

namespace bigtittes::engine::hook::impl::fly {
namespace {

using client::feature::impl::movement::Fly;

using namespace sdk::entity::component;

using Position = std::array<int, 3>;

// BDS mode: a 3x3 of invisible bedrock that only exists on our side, one layer under the feet. the server (bds keeps
// trusting where the client says it stands) sees us walking on air; every block the platform left gets its real state
// back
std::map<Position, std::uintptr_t> placed;
std::uintptr_t placed_player = 0;
bool warned = false;

void restore_all(std::uintptr_t player) {
    const std::uintptr_t bedrock = sdk::world::invisible_bedrock();
    for (const auto& [position, original] : placed) {
        // the server may have put a real block there since; only our own bedrock gets swapped back
        if (sdk::world::block_at(sdk::LocalPlayer::from_address(player), position[0], position[1], position[2]) == bedrock) {
            sdk::world::set_block(sdk::LocalPlayer::from_address(player), position[0], position[1], position[2], original);
        }
    }
    placed.clear();
}

bool is_air(std::uintptr_t block) {
    return block != 0 && !sdk::world::is_solid(sdk::world::block_name(block));
}

void on_write(std::uintptr_t) {
    auto* fly = client::feature::Manager::instance().find<Fly>();
    const std::uintptr_t player = sdk::actor::local_player().address();
    // a different player means a different world: the old blocks are gone with it
    if (player != placed_player) {
        placed.clear();
        placed_player = player;
    }
    const bool active = fly != nullptr && fly->is_enabled() && fly->bds() && player != 0;
    if (!active) {
        warned = false;
        if (!placed.empty() && player != 0) {
            restore_all(player);
        }
        return;
    }
    if (!warned) {
        warned = true;
        if (sdk::world::world_kind(sdk::LocalPlayer::from_address(player)) == sdk::world::WorldKind::server) {
            rendering::ui::notification::push(rendering::ui::notification::Kind::warning, "Fly",
                                              "BDS mode only works on BDS servers", 3.0F);
        }
    }
    const std::uintptr_t bedrock = sdk::world::invisible_bedrock();
    float box[6]{};
    if (bedrock == 0 || !sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(player), kShape, kShapeSize), box, 6)) {
        return;
    }
    const int layer = static_cast<int>(std::floor(box[1])) - 1;
    const int center_x = static_cast<int>(std::floor((box[0] + box[3]) * 0.5F));
    const int center_z = static_cast<int>(std::floor((box[2] + box[5]) * 0.5F));
    std::set<Position> wanted;
    for (int dx = -1; dx <= 1; ++dx) {
        for (int dz = -1; dz <= 1; ++dz) {
            wanted.insert({center_x + dx, layer, center_z + dz});
        }
    }
    for (auto it = placed.begin(); it != placed.end();) {
        if (wanted.contains(it->first)) {
            ++it;
            continue;
        }
        if (sdk::world::block_at(sdk::LocalPlayer::from_address(player), it->first[0], it->first[1], it->first[2]) == bedrock) {
            sdk::world::set_block(sdk::LocalPlayer::from_address(player), it->first[0], it->first[1], it->first[2], it->second);
        }
        it = placed.erase(it);
    }
    for (const Position& position : wanted) {
        if (placed.contains(position)) {
            continue;
        }
        const std::uintptr_t current = sdk::world::block_at(sdk::LocalPlayer::from_address(player), position[0], position[1], position[2]);
        if (is_air(current) && sdk::world::set_block(sdk::LocalPlayer::from_address(player), position[0], position[1], position[2], bedrock)) {
            placed.emplace(position, current);
        }
    }
}

void install() {
    auth_input::listen_write(&on_write);
}

}

const Registration platform{install, nullptr, nullptr};

}
