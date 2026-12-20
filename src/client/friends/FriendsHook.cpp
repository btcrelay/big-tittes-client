#include "engine/sdk/entity/Identifier.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/localPlayer/Turn.hpp"

#include "client/friends/Friends.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/math/Angle.hpp"
#include "rendering/ui/Notification.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace bigtittes::engine::hook::impl::friends {
namespace {

using namespace sdk::entity::component;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr float kRange = 64.0F;
constexpr std::string_view kSection = "\xC2\xA7";

bool ray_hits_box(const float* origin, const float* direction, const float* low, const float* high, float& hit) {
    float enter = 0.0F;
    float leave = kRange;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(direction[axis]) < 1.0e-6F) {
            if (origin[axis] < low[axis] || origin[axis] > high[axis]) {
                return false;
            }
            continue;
        }
        float near_hit = (low[axis] - origin[axis]) / direction[axis];
        float far_hit = (high[axis] - origin[axis]) / direction[axis];
        if (near_hit > far_hit) {
            std::swap(near_hit, far_hit);
        }
        enter = std::max(enter, near_hit);
        leave = std::min(leave, far_hit);
        if (enter > leave) {
            return false;
        }
    }
    hit = enter;
    return true;
}

// bedrock tags read like "[rank] name" with colour codes; the username is the last word of the first line
std::string username(std::string_view tag) {
    std::string plain;
    for (std::size_t at = 0; at < tag.size() && tag[at] != '\n'; ++at) {
        if (tag.substr(at, kSection.size()) == kSection) {
            at += kSection.size();
            continue;
        }
        plain.push_back(tag[at]);
    }
    std::string word;
    std::string last;
    for (const char c : plain) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_') {
            word.push_back(c);
        } else if (!word.empty()) {
            last = std::move(word);
            word.clear();
        }
    }
    return word.empty() ? last : word;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    if (!client::friends::take_crosshair_toggle() || player == 0) {
        return;
    }
    float eye[3]{};
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player_actor, kStateVector, kStateVectorSize), eye, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player_actor, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return;
    }
    const float pitch = rotation[0] / kRadians;
    const float yaw = rotation[1] / kRadians;
    const float look[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const auto self = sdk::entity::identifier_or(sdk::Actor::from_address(player), {}).raw;
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    std::uint32_t closest = 0;
    float closest_hit = kRange;
    for (std::size_t index = 0; index < count; ++index) {
        float hit = 0.0F;
        if (targets[index].player && targets[index].identifier != self &&
            ray_hits_box(eye, look, targets[index].low, targets[index].high, hit) && hit < closest_hit) {
            closest_hit = hit;
            closest = targets[index].identifier;
        }
    }
    if (closest == 0) {
        return;
    }
    const std::string name = username(sdk::actor::name_tag(sdk::actor::actor_of(player_actor, closest)));
    if (name.empty()) {
        return;
    }
    using rendering::ui::notification::Kind;
    if (client::friends::toggle(name)) {
        rendering::ui::notification::push(Kind::info, "Added " + name + " to friends", "", 2.0F);
    } else {
        rendering::ui::notification::push(Kind::info, "Removed " + name + " from friends", "", 2.0F);
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
