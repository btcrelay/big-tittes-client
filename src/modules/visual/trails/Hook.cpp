#include "modules/Manager.hpp"
#include "modules/visual/trails/Trails.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/world/PlayerList.hpp"
#include "engine/sdk/actor/Local.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <unordered_map>
#include <utility>
#include <vector>

namespace bigtittes::engine::hook::impl::trails {
namespace {

using client::feature::impl::visual::Trails;
using Clock = std::chrono::steady_clock;
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr auto kState = sdk::entity::type_hash("StateVectorComponent");
constexpr auto kRotation = sdk::entity::type_hash("ActorRotationComponent");
constexpr auto kHead = sdk::entity::type_hash("ActorHeadRotationComponent");
constexpr auto kBody = sdk::entity::type_hash("MobBodyRotationComponent");
constexpr std::size_t kMaxPlayers = 32;

struct Swing {
    float phase = 0.0F;
    float amount = 0.0F;
};
std::unordered_map<std::uint32_t, Swing> swings;
Clock::time_point scanned_at;
std::uintptr_t last_world = 0;
Clock::time_point skins_at;
std::vector<sdk::world::PlayerEntry> skins;

std::shared_ptr<const sdk::world::PlayerSkin> skin_of(sdk::Actor local, std::uint32_t identifier, bool self) {
    const auto actor = self ? local : sdk::actor::actor_of(local, identifier);
    const std::string tag = sdk::actor::name_tag(actor);
    for (const auto& entry : skins) {
        if (tag == entry.name)
            return entry.skin;
    }
    // Formatting/rank prefixes may decorate the tag. Match an entire account
    // name token, never a substring such as "Alex" inside "Alexandra".
    const auto name_character = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
    };
    for (const auto& entry : skins) {
        const auto at = tag.find(entry.name);
        if (at != std::string::npos && (at == 0 || !name_character(tag[at - 1])) &&
            (at + entry.name.size() == tag.size() || !name_character(tag[at + entry.name.size()])))
            return entry.skin;
    }
    return self && skins.size() == 1 ? skins.front().skin : nullptr;
}

bool collect(sdk::Actor local, std::uint32_t identifier, bool self, Trails::Shown& entry) {
    float state[9]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(local, identifier, kState, 36), state, 9) ||
        !targeting::vanilla_box(local.address(), identifier, entry.low, entry.high)) {
        return false;
    }
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(state[axis]) || !std::isfinite(state[axis + 3]) || !std::isfinite(entry.low[axis]) ||
            !std::isfinite(entry.high[axis]))
            return false;
        entry.position[axis] = state[axis];
        entry.previous[axis] = state[axis + 3];
    }
    if (entry.high[1] - entry.low[1] <= 0.0F || entry.high[1] - entry.low[1] > 3.0F)
        return false;
    entry.identifier = identifier;
    entry.self = self;
    float rotation[2]{};
    if (sdk::entity::read_floats(sdk::entity::find_component(local, identifier, kRotation, 16), rotation, 2)) {
        entry.pitch = rotation[0];
        entry.body_yaw = entry.head_yaw = rotation[1];
    }
    float yaw = 0.0F;
    if (sdk::entity::read_floats(sdk::entity::find_component(local, identifier, kHead, 8), &yaw, 1))
        entry.head_yaw = yaw;
    if (sdk::entity::read_floats(sdk::entity::find_component(local, identifier, kBody, 8), &yaw, 1))
        entry.body_yaw = yaw;
    if (!std::isfinite(entry.pitch) || !std::isfinite(entry.head_yaw) || !std::isfinite(entry.body_yaw))
        return false;
    Swing& swing = swings[identifier];
    const float walked = std::min(std::hypot(state[0] - state[3], state[2] - state[5]) * 4.0F, 1.0F);
    swing.amount += (walked - swing.amount) * 0.4F;
    swing.phase += swing.amount;
    entry.swing = swing.phase;
    entry.swing_amount = swing.amount;
    entry.skin = skin_of(local, identifier, self);
    entry.slim = entry.skin != nullptr && entry.skin->slim;
    return true;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto local = local_player_ref.address();
    auto* module = client::feature::Manager::instance().find<Trails>();
    if (module == nullptr || !module->is_enabled() || local == 0) {
        swings.clear();
        skins.clear();
        last_world = 0;
        return;
    }
    const auto now = Clock::now();
    if (now - scanned_at < kTick)
        return;
    scanned_at = now;
    const auto level = sdk::actor::level_of(local_player_ref);
    if (!level) {
        module->publish(0, {});
        swings.clear();
        last_world = 0;
        return;
    }
    const auto world = level.address() ^ local;
    if (last_world != world) {
        swings.clear();
        skins.clear();
        skins_at = {};
    }
    last_world = world;
    if (now - skins_at >= std::chrono::milliseconds(500)) {
        auto updated = sdk::world::player_list(local_player_ref, true);
        for (auto& entry : updated) {
            if (entry.skin == nullptr)
                continue;
            for (const auto& previous : skins) {
                if (previous.skin != nullptr && previous.skin->hash == entry.skin->hash &&
                    previous.skin->width == entry.skin->width && previous.skin->height == entry.skin->height) {
                    entry.skin = previous.skin;
                    break;
                }
            }
        }
        skins = std::move(updated);
        skins_at = now;
    }
    std::uint32_t self = 0;
    if (!sdk::entity::read_bytes(local + layout::Lookup::ContextIdentifier, &self, sizeof(self)))
        return;
    std::vector<Trails::Shown> shown;
    Trails::Shown own;
    if (!collect(player_actor, self, true, own))
        return;
    if (module->show_self())
        shown.push_back(own);
    if (module->show_players()) {
        std::array<targeting::Target, targeting::max_targets> targets{};
        const auto count = targeting::living(local, targets);
        for (std::size_t index = 0; index < count && shown.size() < kMaxPlayers; ++index) {
            const auto& target = targets[index];
            if (!target.player || target.identifier == self)
                continue;
            float distance = 0.0F;
            for (int axis = 0; axis < 3; ++axis) {
                const float delta = target.position[axis] - own.position[axis];
                distance += delta * delta;
            }
            if (distance > 4096.0F)
                continue;
            Trails::Shown entry;
            if (collect(player_actor, target.identifier, false, entry))
                shown.push_back(entry);
        }
    }
    std::erase_if(swings, [&](const auto& entry) {
        return std::none_of(shown.begin(), shown.end(), [&](const auto& player) {
            return player.identifier == entry.first;
        });
    });
    module->publish(world, std::move(shown));
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install};

}
