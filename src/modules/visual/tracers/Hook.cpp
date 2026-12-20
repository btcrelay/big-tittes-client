#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/antiBot/AntiBot.hpp"
#include "modules/visual/tracers/Tracers.hpp"
#include "client/friends/Friends.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/network/FakePlayer.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bigtittes::engine::hook::impl::tracers {
namespace {

using client::feature::impl::visual::Tracers;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;

constexpr std::uint32_t kRuntimeId = sdk::entity::type_hash("RuntimeIDComponent");
constexpr float kPlayerEyeHeight = 1.62F;
// everything else looks out from 85% of its height, the game's default eye height
constexpr float kEyeRatio = 0.85F;
constexpr float kMaximumHue = 0.35F;
constexpr float kDegrees = logic::kDegreesPerRadian;
// someone whose line of sight passes within this many blocks of us counts as looking at us
constexpr float kFocusRadius = 5.0F;
constexpr auto kTick = std::chrono::milliseconds(50);

Clock::time_point scanned_at{};
bool published = false;

Tracers* module() {
    return client::feature::Manager::instance().enabled<Tracers>();
}

struct Entry {
    Tracers::Shown line;
    targeting::Target target;
    float distance = 0.0F;
    bool player = false;
    bool visible = false;
    std::optional<std::array<float, 3>> team_color;
};

ImU32 to_u32(const std::array<float, 4>& color) {
    return ImGui::ColorConvertFloat4ToU32({color[0], color[1], color[2], color[3]});
}

bool in_range(const client::feature::setting::Range& range, float distance) {
    return distance >= range.low() && distance <= range.high();
}

// java's HSBtoRGB, wrapping the hue the same way
ImU32 hsb(float hue, int alpha) {
    hue -= std::floor(hue);
    const ImVec4 rgb = ImColor::HSV(hue, 1.0F, 1.0F);
    return IM_COL32(static_cast<int>(rgb.x * 255.0F + 0.5F), static_cast<int>(rgb.y * 255.0F + 0.5F),
                    static_cast<int>(rgb.z * 255.0F + 0.5F), alpha);
}

// red when close, through yellow, to green past the median distance, which also fades out down to 150 alpha
void color_by_distance(std::vector<Entry>& entries) {
    std::vector<float> distances;
    for (const Entry& entry : entries) {
        distances.push_back(entry.distance);
    }
    std::sort(distances.begin(), distances.end());
    const double median = distances[distances.size() / 2];
    if (!(median > 0.0)) {
        return;
    }
    for (Entry& entry : entries) {
        const double distance = entry.distance;
        const double offset = static_cast<double>(std::llround(distance / 3.0) * 3) - median / 3.0;
        float hue = static_cast<float>(kMaximumHue * (offset / median));
        if (distance > median) {
            hue = kMaximumHue;
        }
        int alpha = 255;
        if (distance > median && (alpha = static_cast<int>(255.0 / (distance / median))) < 150) {
            alpha = 150;
        }
        entry.line.color = hsb(hue, alpha);
    }
}

// whether this player looks our way: their view carried out to our distance lands within 5 blocks of us
bool focusing(sdk::Actor player, const Entry& entry, const float* own_feet) {
    float rotation[2]{};
    if (!sdk::entity::read_floats(
            sdk::entity::find_component(player, entry.target.identifier, kActorRotation, kActorRotationSize), rotation,
            2)) {
        return false;
    }
    const float angle = (rotation[1] + 90.0F) / kDegrees;
    const float x = entry.line.feet[0] + std::cos(angle) * entry.distance;
    const float z = entry.line.feet[2] + std::sin(angle) * entry.distance;
    return std::hypot(x - own_feet[0], z - own_feet[2]) < kFocusRadius;
}

void highlight_focusing(std::uintptr_t player, std::vector<Entry>& entries, const float* own_feet) {
    std::vector<bool> focused(entries.size(), false);
    bool any = false;
    for (std::size_t index = 0; index < entries.size(); ++index) {
        focused[index] = focusing(sdk::Actor::from_address(player), entries[index], own_feet);
        any = any || focused[index];
    }
    if (!any) {
        return;
    }
    for (std::size_t index = 0; index < entries.size(); ++index) {
        if (!entries[index].visible) {
            continue;
        }
        entries[index].line.width = focused[index] ? 3.0F : 0.75F;
        entries[index].line.focused = focused[index];
    }
}

std::vector<Tracers::Shown> collect(const Tracers& tracers, std::uintptr_t player) {
    std::vector<Tracers::Shown> shown;
    float eye[3]{};
    float own_box[6]{};
    std::uint32_t self = 0;
    if (!sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(player), kStateVector, kStateVectorSize), eye, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(player), kShape, kShapeSize), own_box, 6) ||
        !sdk::entity::read_bytes(player + kContextIdentifier, &self, sizeof(self))) {
        return shown;
    }
    const float own_feet[3]{(own_box[0] + own_box[3]) * 0.5F, own_box[1], (own_box[2] + own_box[5]) * 0.5F};
    const auto* anti_bot = client::feature::Manager::instance().find<client::feature::impl::misc::AntiBot>();
    const auto friends = client::friends::settings();

    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    std::vector<Entry> entries;
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (target.identifier == self) {
            continue;
        }
        // the cheap checks first: most living entities are mobs a disabled category throws out straight away
        const bool mob = !target.player && targeting::is_mob(player, target.identifier);
        if (target.player ? !tracers.players() : mob ? !tracers.mobs() : !tracers.animals()) {
            continue;
        }
        float low[3]{};
        float high[3]{};
        if (!targeting::vanilla_box(player, target.identifier, low, high)) {
            continue;
        }
        Entry entry;
        entry.target = target;
        entry.player = target.player;
        entry.line.feet[0] = (low[0] + high[0]) * 0.5F;
        entry.line.feet[1] = low[1];
        entry.line.feet[2] = (low[2] + high[2]) * 0.5F;
        entry.distance = std::sqrt((entry.line.feet[0] - own_feet[0]) * (entry.line.feet[0] - own_feet[0]) +
                                   (entry.line.feet[1] - own_feet[1]) * (entry.line.feet[1] - own_feet[1]) +
                                   (entry.line.feet[2] - own_feet[2]) * (entry.line.feet[2] - own_feet[2]));
        if (target.player ? tracers.player_distance_check() && !in_range(tracers.player_distance(), entry.distance)
                : mob     ? tracers.mob_distance_check() && !in_range(tracers.mob_distance(), entry.distance)
                          : tracers.animal_distance_check() && !in_range(tracers.animal_distance(), entry.distance)) {
            continue;
        }
        std::uint64_t runtime_id = 0;
        if (sdk::entity::read_bytes(
                sdk::entity::find_component(sdk::Actor::from_address(player), target.identifier, kRuntimeId, sizeof(runtime_id)), &runtime_id,
                sizeof(runtime_id)) &&
            sdk::network::is_fake_player(runtime_id)) {
            continue;
        }
        if ((!tracers.show_invisibles() && targeting::invisible_without_equipment(player, target.identifier)) ||
            targeting::is_bot(player, target, eye)) {
            continue;
        }
        if (target.player) {
            const std::string tag = sdk::actor::name_tag(sdk::actor::actor_of(sdk::Actor::from_address(player), target.identifier));
            const bool friend_ = client::friends::is_friend(tag);
            if (tracers.enemy_only() && (friend_ || targeting::is_teammate(player, target))) {
                continue;
            }
            entry.line.color = friend_ && friends.recolor_visuals ? to_u32(friends.color) : tracers.player_color();
            entry.line.eye_height = kPlayerEyeHeight;
            if (anti_bot != nullptr) {
                entry.team_color = anti_bot->visual_team_color(tag);
            }
        } else {
            entry.line.color = mob ? tracers.mob_color() : tracers.animal_color();
            entry.line.eye_height = (high[1] - low[1]) * kEyeRatio;
        }
        entry.line.identifier = target.identifier;
        float state[9]{};
        if (sdk::entity::read_floats(
                sdk::entity::find_component(sdk::Actor::from_address(player), target.identifier, kStateVector, kStateVectorSize), state, 9)) {
            for (int axis = 0; axis < 3; ++axis) {
                entry.line.position[axis] = state[axis];
                entry.line.delta[axis] = state[axis] - state[axis + 3];
            }
        }
        entries.push_back(std::move(entry));
    }
    if (entries.empty()) {
        return shown;
    }
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.distance < b.distance;
    });
    if (tracers.color_by_distance()) {
        color_by_distance(entries);
    }
    if (tracers.highlight_focusing()) {
        for (Entry& entry : entries) {
            entry.visible = targeting::visible(player, eye, entry.target);
        }
        highlight_focusing(player, entries, own_feet);
    }
    // closest drawn last, on top
    for (auto entry = entries.rbegin(); entry != entries.rend(); ++entry) {
        if (entry->player && entry->team_color) {
            const auto& team = *entry->team_color;
            entry->line.color = to_u32({team[0], team[1], team[2], 1.0F});
        }
        shown.push_back(entry->line);
    }
    return shown;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    Tracers* tracers = module();
    if (tracers == nullptr || player == 0) {
        if (published) {
            if (auto* any = client::feature::Manager::instance().find<Tracers>()) {
                any->publish({});
            }
            published = false;
        }
        return;
    }
    const auto now = Clock::now();
    if (now - scanned_at < kTick) {
        return;
    }
    scanned_at = now;
    tracers->publish(collect(*tracers, player));
    published = true;
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install};

}
