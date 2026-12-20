#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/game/freelook/Freelook.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/Options.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bigtittes::engine::hook::impl::freelook {
namespace {

using client::feature::impl::game::Freelook;

// the camera's own look: yaw and pitch in radians, then the yaw the mouse added this frame
constexpr std::uint32_t kDirectLook = sdk::entity::type_hash("MinecraftCamera::CameraDirectLookComponent");
constexpr std::size_t kDirectLookSize = 20;
constexpr std::uintptr_t kPendingYaw = 8;
constexpr std::size_t kMaxCameras = 16;
constexpr int kThirdPersonBehind = 1;
constexpr float kPi = 3.14159265F;

struct Saved {
    std::uintptr_t component = 0;
    float look[2]{};
};

Detour tick_hook;
std::atomic_bool holding_player{false};
std::vector<Saved> saved;
int saved_perspective = -1;
bool active = false;

Freelook* module() {
    return client::feature::Manager::instance().enabled<Freelook>();
}

// while looking around the player keeps its rotation; the camera turns on its own
void on_tick(void* system) {
    if (holding_player.load()) {
        return;
    }
    tick_hook.call<void>(system);
}

float wrap_radians(float angle) {
    angle = std::fmod(angle + kPi, 2.0F * kPi);
    return (angle < 0.0F ? angle + 2.0F * kPi : angle) - kPi;
}

void start(const Freelook& freelook, std::uintptr_t player) {
    saved.clear();
    saved_perspective = sdk::options::perspective();
    std::array<sdk::entity::Found, kMaxCameras> cameras{};
    const std::size_t count = sdk::entity::each_with(sdk::Actor::from_address(player), kDirectLook, kDirectLook, kDirectLookSize, cameras);
    for (std::size_t index = 0; index < count; ++index) {
        Saved entry{cameras[index].component};
        if (!sdk::entity::read_floats(entry.component, entry.look, 2)) {
            continue;
        }
        saved.push_back(entry);
        if (freelook.backward()) {
            const float turned = wrap_radians(entry.look[0] + kPi);
            sdk::entity::write_bytes(entry.component, &turned, sizeof(turned));
        }
    }
    holding_player = true;
    active = true;
}

// the camera goes back to where the player still faces, so letting go doesn't turn the player
void stop() {
    for (const Saved& entry : saved) {
        const float pending = 0.0F;
        sdk::entity::write_bytes(entry.component, entry.look, sizeof(entry.look));
        sdk::entity::write_bytes(entry.component + kPendingYaw, &pending, sizeof(pending));
    }
    saved.clear();
    if (saved_perspective >= 0) {
        sdk::options::set_perspective(saved_perspective);
    }
    saved_perspective = -1;
    holding_player = false;
    active = false;
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player = local_player_ref.address();
    const Freelook* freelook = module();
    const bool looking = freelook != nullptr && player != 0 && freelook->looking();
    if (!looking) {
        if (active) {
            stop();
        }
        return;
    }
    if (!active) {
        start(*freelook, player);
    }
    if (sdk::options::perspective() != kThirdPersonBehind) {
        sdk::options::set_perspective(kThirdPersonBehind);
    }
    if (delta != nullptr) {
        const auto scale = static_cast<float>(freelook->sensitivity_scale());
        delta[0] *= scale;
        delta[1] *= scale;
    }
}

void install() {
    if (!tick_hook) {
        tick_hook.attach(memory::resolve<void>(offsets::UpdatePlayerFromCamera::Tick),
                         reinterpret_cast<void*>(&on_tick));
    }
    local_player::listen_turn(&on_turn);
}

void remove() {
    if (active) {
        stop();
    }
    tick_hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}
