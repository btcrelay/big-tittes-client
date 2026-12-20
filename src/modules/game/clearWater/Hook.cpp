#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/game/clearWater/ClearWater.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <cstdint>

namespace bigtittes::engine::hook::impl::game {
namespace {

using client::feature::impl::game::ClearWater;

// far past any render distance: with the fog starting there, water is as clear as air
constexpr float kFogStart = 10000.0F;
constexpr float kFogEnd = 10000.0F;

Detour hook;

// the water fog is picked fresh every frame, so it's pushed back out right after the game chose it
void on_update_fog(void* camera, void* frame, float alpha) {
    hook.call<void>(camera, frame, alpha);
    const auto* module = client::feature::Manager::instance().find<ClearWater>();
    const auto base = reinterpret_cast<std::uintptr_t>(camera);
    std::uint8_t in_water = 0;
    if (module == nullptr || !module->is_enabled() || !sdk::entity::read_byte(base + layout::Fog::InWater, in_water) ||
        (in_water & 1) == 0) {
        return;
    }
    const float distances[2]{kFogStart, kFogEnd};
    sdk::entity::write_bytes(base + layout::Fog::Start, &distances[0], sizeof(float));
    sdk::entity::write_bytes(base + layout::Fog::End, &distances[1], sizeof(float));
}

void install() {
    if (!hook) {
        hook.attach(memory::resolve<void>(offsets::LevelRendererCamera::UpdateFog),
                    reinterpret_cast<void*>(&on_update_fog));
    }
}

void remove() {
    hook.detach();
}

}

const Registration clear_water{install, nullptr, remove};

}
