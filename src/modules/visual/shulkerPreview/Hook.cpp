#include "engine/hook/Manager.hpp"
#include "engine/hook/container/Screen.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "modules/Manager.hpp"
#include "modules/visual/shulkerPreview/ShulkerPreview.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/sdk/world/Hit.hpp"


#include <array>
#include <string>
#include <utility>

namespace bigtittes::engine::hook::impl::shulker_preview {
namespace {
using client::feature::impl::visual::ShulkerPreview;

bool is_shulker(std::uintptr_t player, const ShulkerPreview::Position& position) {
    const auto block = sdk::world::block_at(sdk::LocalPlayer::from_address(player), position[0], position[1], position[2]);
    const std::string name = sdk::world::bare_block_name(block);
    return !client::feature::impl::visual::shulker_block_name(name).empty();
}

void on_screen(void* controller) {
    auto* preview = client::feature::Manager::instance().enabled<ShulkerPreview>();
    const auto player = sdk::actor::local_player().address();
    ShulkerPreview::Position position{};
    const bool located = player != 0 && container::block_position(controller, position);
    const bool collection = located && container::has_collection(controller, "container_items");
    const std::string name = located ? sdk::world::bare_block_name(sdk::world::block_at(sdk::LocalPlayer::from_address(player), position[0], position[1], position[2])) : "unresolved";
    if (preview == nullptr || !collection || !is_shulker(player, position)) return;
    ShulkerPreview::Items items{};
    for (int i = 0; i < 27; ++i) {
        (void)container::read_item(controller, "container_items", i, items[static_cast<std::size_t>(i)]);
    }
    preview->remember(sdk::world::player_region(sdk::LocalPlayer::from_address(player)), position, std::move(items));
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    auto* preview = client::feature::Manager::instance().enabled<ShulkerPreview>();
    if (preview == nullptr) return;
    const auto world = sdk::world::player_region(local_player_ref);
    sdk::world::Hit hit;
    if (world == 0 || !sdk::world::hit_result(local_player_ref, hit) || !hit.block) {
        preview->target(world, nullptr);
        return;
    }
    const ShulkerPreview::Position position{hit.x, hit.y, hit.z};
    const auto block = sdk::world::block_at(local_player_ref, position[0], position[1], position[2]);
    const std::string name = sdk::world::bare_block_name(block);
    const std::string canonical = client::feature::impl::visual::shulker_block_name(name);
    const bool shulker = !canonical.empty();
    preview->target(world, shulker ? &position : nullptr, canonical);
}

void install() {
    container::listen_tick(&on_screen);
    local_player::listen_turn(&on_turn);
}
}
const Registration registration{install, nullptr, nullptr};
}
