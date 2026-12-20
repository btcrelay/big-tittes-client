#include "engine/hook/Manager.hpp"

#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "modules/Manager.hpp"
#include "modules/combat/criticals/Criticals.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <atomic>
#include <cstdint>

namespace bigtittes::engine::hook::impl::criticals {
namespace {

using client::feature::impl::combat::Criticals;

constexpr std::uint64_t kVerticalCollision = 1ULL << 50;
// bedrock's auth input has no onGround: the server works out falling from the heights we send. up to the first height,
// down to the second, repeat: every second packet reads as falling, which is what makes a hit critical
constexpr float kPeak = 0.11F;
constexpr float kDip = 0.0625F;
// each cycle adds kPeak - kDip of fall distance; land well before it could ever hurt
constexpr int kMaxCycles = 30;

std::atomic_bool armed{false};
int phase = 0;
int cycles = 0;
float last_offset = 0.0F;

// read on the game thread: holding attack while standing on dry ground, not flying
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    const bool enabled = client::feature::Manager::instance().enabled<Criticals>() != nullptr;
    sdk::actor::View view;
    armed.store(enabled && player != 0 && !rendering::is_menu_visible() && rendering::is_game_cursor_locked() &&
                platform::input::held(platform::input::Action::attack) && sdk::actor::read_view(player_actor, view) &&
                view.on_ground && !sdk::actor::in_liquid(player_actor) && !sdk::actor::is_flying());
}

void on_write(std::uintptr_t packet) {
    float offset = 0.0F;
    if (armed.load() && cycles < kMaxCycles) {
        offset = phase == 0 ? kPeak : kDip;
        if (phase == 1)
            ++cycles;
        phase ^= 1;
    } else {
        phase = 0;
        if (!armed.load())
            cycles = 0;
    }
    if (offset == 0.0F && last_offset == 0.0F)
        return;
    float position[3]{};
    float delta[3]{};
    std::uint64_t input = 0;
    if (!sdk::entity::read_floats(packet + auth_input::position, position, 3) ||
        !sdk::entity::read_floats(packet + auth_input::delta, delta, 3) ||
        !sdk::entity::read_bytes(packet + auth_input::input_data, &input, sizeof(input)))
        return;
    position[1] += offset;
    delta[1] += offset - last_offset;
    if (offset != 0.0F)
        input &= ~kVerticalCollision;
    last_offset = offset;
    sdk::entity::write_bytes(packet + auth_input::position, position, sizeof(position));
    sdk::entity::write_bytes(packet + auth_input::delta, delta, sizeof(delta));
    sdk::entity::write_bytes(packet + auth_input::input_data, &input, sizeof(input));
}

void install() {
    local_player::listen_turn(&on_turn);
    auth_input::listen_write(&on_write);
}

void remove() {
    armed.store(false);
    phase = cycles = 0;
    last_offset = 0.0F;
}

}

const Registration registration{install, nullptr, remove};

}
