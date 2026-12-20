#include "modules/visual/chams/Style.hpp"

#include "modules/Manager.hpp"
#include "modules/visual/esp/ESP.hpp"
#include "modules/visual/chams/Reload.hpp"
#ifdef _WIN32
#include "modules/player/backTrack/BackTrack.hpp"
#endif
#include "engine/hook/firstPerson/View.hpp"
#include "engine/hook/screenView/Render.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/memory/Access.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/TimeOfDay.hpp"
#include "platform/Log.hpp"

#include <atomic>
#include <chrono>
#include <cmath>

namespace bigtittes::engine::hook::impl::chams::style {
namespace {

using client::feature::impl::visual::Chams;
using client::feature::impl::visual::ESP;
using Clock = std::chrono::steady_clock;

constexpr std::uint32_t kPlayer = sdk::entity::type_hash("PlayerComponent");
constexpr std::uint32_t kItemActor = sdk::entity::type_hash("ItemActorFlagComponent");
constexpr unsigned kMaterialShift = 4; // material index rides in the control red flags above the entity-mask bits
constexpr unsigned kSunShift = 7;      // then 6 bits of sun angle; red stays exact to ~1/512 under that
constexpr int kChrome = 3;

Chams* chams_module = nullptr;
ESP* esp_module = nullptr;
#ifdef _WIN32
client::feature::impl::player::BackTrack* backtrack_module = nullptr;
#endif
const Clock::time_point started_at = Clock::now();

bool shader_target(sdk::Actor actor, bool player, bool local, bool viewmodel) {
    if (esp_module == nullptr || screen_view::rendering())
        return false;
    const auto shader = esp_module->shader_style();
    if (!shader.enabled || sdk::entity::has_component(actor, sdk::entity::type_hash("IsDeadFlagComponent")))
        return false;
    if (local)
        return viewmodel && shader.hands;
    const auto flags = sdk::entity::find_component(actor, sdk::entity::type_hash("ActorDataFlagComponent"), 24);
    std::uint8_t first = 0;
    if (!shader.invisibles && flags && memory::read(flags, &first, 1) && (first & (1u << 5)))
        return false;
    std::uint32_t identifier = 0;
    if (!memory::read(actor.address() + layout::Lookup::ContextIdentifier, &identifier, sizeof(identifier)))
        return false;
    if (player) {
        if (!shader.players || sdk::entity::has_component(actor, sdk::entity::type_hash("IsSpectatorFlagComponent")))
            return false;
        targeting::Target target;
        target.identifier = identifier;
        target.player = true;
        return !targeting::is_teammate(sdk::actor::local_player().address(), target) &&
            (!esp_module->hide_bots() || esp_module->shows(identifier));
    }
    if (shader.animals && targeting::is_animal(actor.address(), identifier))
        return true;
    if (shader.mobs && targeting::is_mob(actor.address(), identifier))
        return true;
    return shader.crystals && targeting::entity_type(actor.address(), identifier) == "ender_crystal";
}

}

void install() {
    chams_module = client::feature::Manager::instance().find<Chams>();
    esp_module = client::feature::Manager::instance().find<ESP>();
#ifdef _WIN32
    backtrack_module = client::feature::Manager::instance().find<client::feature::impl::player::BackTrack>();
#endif
}

Chams* module() {
    return chams_module;
}

std::array<float, 4> shader_color(const Chams::Style& style, bool hurt, unsigned mask_flags) {
    auto color = style.color;
    unsigned flags = mask_flags | (static_cast<unsigned>(style.material & 7) << kMaterialShift);
    if (style.material == kChrome) {
        const auto sun = static_cast<unsigned>(std::lround(sdk::world::time_of_day() * 64.0F)) & 63u;
        flags |= sun << kSunShift;
    }
    color[0] += 2.0F * static_cast<float>(flags);
    const float seconds = std::chrono::duration<float>(Clock::now() - started_at).count();
    const float phase = std::fmod(seconds * style.speed, 62.831853F);
    const bool preview = screen_view::rendering();
    color[3] =
        -((preview ? 65536.0F : 0.0F) + (hurt ? 16384.0F : 0.0F) +
          (style.through_walls && !preview ? 8192.0F : 1024.0F) + std::floor(phase * 60.0F) + style.color[3] * 0.99F);
    return color;
}


Draw draw(std::uintptr_t actor, bool item) {
    const auto actor_ref = sdk::Actor::from_address(actor);
    Draw result;
    if (chams_module == nullptr || actor == 0 || !reload::ready())
        return result;
    result.style = chams_module->style();
    const bool player = sdk::entity::has_component(actor_ref, kPlayer);
    const bool local = actor == sdk::actor::local_player().address();
    const bool preview = screen_view::rendering();
    const bool viewmodel = local && !preview && first_person::game_first_person();
    bool chams = result.style.enabled && result.style.color[3] > 0 &&
        ((player && (!local || result.style.self)) ||
         (result.style.items && sdk::entity::has_component(actor_ref, kItemActor)));
    if (item && viewmodel && !result.style.items)
        chams = false;
    result.gloss = chams && (!item || result.style.items);
    if (item && chams && !result.gloss && !result.style.through_walls && !result.style.outline)
        chams = false;
    const bool esp = shader_target(actor_ref, player, local, viewmodel);
#if defined(_WIN32) && defined(BIGTITTES_DEBUG_LOGS)
    if (esp) {
        static std::atomic_flag marked;
        if (!marked.test_and_set(std::memory_order_relaxed))
            platform::log::write("entity-mask", "Shader ESP marked a native model");
    }
#endif
    const bool outline = chams && result.style.outline && !preview;
    bool backtrack = false;
#ifdef _WIN32
    backtrack = !preview && !local && backtrack_module && backtrack_module->outlines(actor);
#endif
    result.mask_flags = (esp ? 1u : 0u) | (outline ? 2u : 0u) | (!chams && (esp || backtrack) ? 4u : 0u) |
        (backtrack ? 8u : 0u);
    result.apply = chams || esp || backtrack;
    if (!chams && (esp || backtrack)) {
        result.style.enabled = true;
        result.style.color = {0, 0, 0, 1};
        result.style.through_walls = false;
    }
    if (viewmodel || preview)
        result.style.through_walls = false;
    return result;
}


}
