#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/tabList/TabList.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/world/PlayerList.hpp"
#include "engine/sdk/world/Session.hpp"
#include "platform/Input.hpp"

#include <algorithm>
#include <chrono>

namespace bigtittes::engine::hook::impl::tab_list {
namespace {

using client::feature::impl::misc::TabList;
using Clock = std::chrono::steady_clock;

constexpr auto kRefresh = std::chrono::milliseconds(250);

Clock::time_point read_at{};

// the list belongs to the game thread's packet handler, so it's copied out here and drawn from the copy
void on_turn(sdk::LocalPlayer player, float*) {
    auto* tab_list = client::feature::Manager::instance().find<TabList>();
    const auto now = Clock::now();
    if (tab_list == nullptr || !tab_list->is_enabled() || !platform::input::held(platform::input::Action::tab) ||
        !player) {
        read_at = {};
        return;
    }
    if (now - read_at < kRefresh) {
        return;
    }
    read_at = now;
    std::vector<sdk::world::PlayerEntry> players = sdk::world::player_list(player);
    if (players.empty() && sdk::world::world_kind(player) == sdk::world::WorldKind::local) {
        auto name = sdk::actor::name_tag(sdk::as_actor(player));
        players.push_back({name.empty() ? "Local Player" : std::move(name)});
    }
    // java's order with no teams: by name, case sensitive
    std::sort(players.begin(), players.end(), [](const auto& left, const auto& right) {
        return left.name < right.name;
    });
    tab_list->publish(std::move(players));
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install};

}
