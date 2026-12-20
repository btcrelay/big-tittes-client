#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/visual/explosions/Explosions.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/View.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace bigtittes::engine::hook::impl::explosions {
namespace {

using client::feature::impl::visual::Explosions;
using Clock = std::chrono::steady_clock;

constexpr auto kTick = std::chrono::milliseconds(50);

Clock::time_point ticked_at{};
// ticks since each tnt was first seen, the pulse runs on it
std::unordered_map<std::uint32_t, int> ages;

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    auto* explosions = client::feature::Manager::instance().find<Explosions>();
    if (explosions == nullptr || !explosions->is_enabled()) {
        ages.clear();
        return;
    }
    const auto now = Clock::now();
    const bool ticked = now - ticked_at >= kTick;
    if (ticked) {
        ticked_at = now;
    }
    sdk::actor::View view;
    if (!sdk::actor::read_view(sdk::as_actor(local_player_ref), view)) {
        return;
    }
    std::vector<Explosions::Shown> shown;
    std::unordered_map<std::uint32_t, int> seen;
    for (const targeting::Entity& tnt : targeting::entities_of_type(player, "tnt")) {
        int age = 0;
        if (const auto found = ages.find(tnt.identifier); found != ages.end()) {
            age = found->second + (ticked ? 1 : 0);
        }
        seen.emplace(tnt.identifier, age);
        Explosions::Shown entry;
        entry.identifier = tnt.identifier;
        entry.age_ticks = age;
        std::copy(std::begin(tnt.position), std::end(tnt.position), entry.position);
        std::copy(std::begin(tnt.previous), std::end(tnt.previous), entry.previous);
        shown.push_back(entry);
    }
    ages = std::move(seen);
    const float feet[3]{static_cast<float>(view.x), static_cast<float>(view.y), static_cast<float>(view.z)};
    explosions->publish(std::move(shown), feet);
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
