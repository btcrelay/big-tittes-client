#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/timer/Timer.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/network/LevelEvent.hpp"

#include <chrono>
#include <cstdint>

namespace bigtittes::engine::hook::impl::timer {
namespace {

using client::feature::impl::misc::Timer;
using Clock = std::chrono::steady_clock;

// the scale is set again every so often: a server sending its own SimTimeScale, or a world change, would undo it
constexpr auto kResend = std::chrono::milliseconds(500);

float applied = 1.0F;
Clock::time_point sent_at{};

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    const auto* timer = client::feature::Manager::instance().find<Timer>();
    const float wanted = timer != nullptr && timer->is_enabled() && player != 0 ? timer->speed() : 1.0F;
    const auto now = Clock::now();
    if (wanted == 1.0F && applied == 1.0F) {
        return;
    }
    if (wanted == applied && now - sent_at < kResend) {
        return;
    }
    if (sdk::network::set_sim_time_scale(wanted)) {
        applied = wanted;
        sent_at = now;
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

// unloading mid-boost would leave the game sped up for good
void remove() {
    if (applied != 1.0F) {
        sdk::network::set_sim_time_scale(1.0F);
        applied = 1.0F;
    }
}

}

const Registration registration{install, nullptr, remove};

}
