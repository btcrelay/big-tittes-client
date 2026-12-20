#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/game/weather/Weather.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <array>

namespace bigtittes::engine::hook::impl::game {
namespace {

using client::feature::impl::game::Weather;
using Levels = std::array<float, 6>;

Detour hook;
// the real levels from the moment the module turned on, handed back when it turns off
Levels saved{};
std::uintptr_t saved_weather = 0;

void on_tick(void* weather) {
    hook.call<void>(weather);
    const auto* module = client::feature::Manager::instance().find<Weather>();
    const auto address = reinterpret_cast<std::uintptr_t>(weather) + layout::Weather::Levels;
    const bool active = module != nullptr && module->is_enabled();
    if (!active) {
        if (saved_weather == reinterpret_cast<std::uintptr_t>(weather)) {
            sdk::entity::write_bytes(address, saved.data(), sizeof(saved));
            saved_weather = 0;
        }
        return;
    }
    if (saved_weather != reinterpret_cast<std::uintptr_t>(weather) &&
        sdk::entity::read_bytes(address, saved.data(), sizeof(saved))) {
        saved_weather = reinterpret_cast<std::uintptr_t>(weather);
    }
    // clear zeroes rain and thunder; raining sets rain only, like the reference
    const float rain = module->raining() ? 1.0F : 0.0F;
    Levels levels{rain, rain, rain, 0.0F, 0.0F, 0.0F};
    if (module->raining()) {
        std::copy(saved.begin() + 3, saved.end(), levels.begin() + 3);
    }
    sdk::entity::write_bytes(address, levels.data(), sizeof(levels));
}

void install() {
    if (!hook) {
        hook.attach(memory::resolve<void>(offsets::Weather::Tick), reinterpret_cast<void*>(&on_tick));
    }
}

void remove() {
    hook.detach();
}

}

const Registration weather{install, nullptr, remove};

}
