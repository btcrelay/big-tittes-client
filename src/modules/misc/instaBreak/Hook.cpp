#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "engine/hook/blockBreak/Progress.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "modules/Manager.hpp"
#include "modules/misc/instaBreak/InstaBreak.hpp"

#include <cmath>

namespace bigtittes::engine::hook::impl::insta_break {
namespace {

using client::feature::impl::misc::InstaBreak;

// far past what any block's hardness needs for one tick; a factor rather than a constant keeps AutoTool's ranking of
// the hotbar's tools in the same order
constexpr float kSpeedFactor = 10000.0F;

Detour speed_hook;

bool active() {
    return client::feature::Manager::instance().enabled<InstaBreak>() != nullptr;
}

// Player::getDestroySpeed(player, block). the client's break progress and the integrated server's check of that break
// both come from here, so in singleplayer the two agree instead of the server putting the block back
float on_destroy_speed(void* player, void* block) {
    const float speed = speed_hook.call<float>(player, block);
    return active() && std::isfinite(speed) && speed > 0.0F ? speed * kSpeedFactor : speed;
}

// servers that only check the client's progress still get the full bar right away
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    if (!local_player_ref || !active())
        return;
    const float progress = block_break::destroy_progress(player);
    if (progress > 0.0F && progress < 1.0F)
        block_break::set_destroy_progress(player, 1.0F);
}

void install() {
    local_player::listen_turn(&on_turn);
    if (offsets::Player::GetDestroySpeed == 0)
        return;
    if (speed_hook) {
        speed_hook.enable();
    } else if (auto* site = memory::resolve<void>(offsets::Player::GetDestroySpeed)) {
        speed_hook.attach(site, reinterpret_cast<void*>(&on_destroy_speed));
    }
}

void remove() {
    if (speed_hook)
        speed_hook.disable();
}

}

const Registration registration{install, nullptr, remove};

}
