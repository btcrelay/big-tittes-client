#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/visual/nameTags/NameTags.hpp"
#include "client/friends/Friends.hpp"
#include "engine/abi/String.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "modules/misc/murderFinder/Hook.hpp"
#include "engine/hook/nameTag/Render.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/Effects.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/actor/Players.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/network/FakePlayer.hpp"
#include "engine/sdk/Layout.hpp"

#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bigtittes::engine::hook::impl::name_tags {
namespace {

using client::feature::impl::visual::NameTags;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;

constexpr std::uint32_t kRuntimeId = sdk::entity::type_hash("RuntimeIDComponent");
constexpr int kArmorSlots = 4;
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr float kTagTolerance = 0.05F;
constexpr std::string_view kSection = "\xC2\xA7";
constexpr int kStrength = 5;

// the enchantments a tag spells out, by bedrock id, with the letter they start with
constexpr std::pair<int, char> kShownEnchants[]{{0, 'p'},  {17, 'u'}, {9, 's'},  {13, 'f'}, {15, 'e'},
                                                {2, 'f'},  {19, 'p'}, {21, 'f'}, {20, 'p'}, {18, 'f'},
                                                {22, 'i'}, {5, 't'},  {12, 'k'}};

Clock::time_point scanned_at{};
bool published = false;
int tick = 0;

// names, items and bot verdicts are slow to read and barely change, so each entity rebuilds them every 10 ticks
// (staggered by id so a full lobby doesn't rebuild all at once) and reuses them in between
constexpr int kRebuildTicks = 10;

struct Options {
    bool health = false;
    bool distance = false;
    bool effects = false;
    bool equipment = false;
    bool strength = false;

    bool operator==(const Options&) const = default;
};

struct Cached {
    NameTags::Shown tag;
    Options options;
    int distance = 0;
    bool bot = false;
};

std::unordered_map<std::uint32_t, Cached> cache;

NameTags* module() {
    return client::feature::Manager::instance().enabled<NameTags>();
}

std::string section(char code) {
    return std::string(kSection) + code;
}

// one decimal at most, halves kept: 9.5, 10
std::string half_steps(float value) {
    const double rounded = std::floor((value + 0.25) / 0.5) * 0.5;
    char buffer[32]{};
    if (rounded == std::floor(rounded)) {
        std::snprintf(buffer, sizeof(buffer), "%d", static_cast<int>(rounded));
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.1f", rounded);
    }
    return buffer;
}

// a mob with no name tag goes by its type: "minecraft:cave_spider" reads "Cave Spider"
std::string type_name(std::uintptr_t actor) {
    std::string type = actor != 0 ? abi::read_string(actor + layout::NameTag::ActorIdentifier, 160) : std::string();
    if (const auto bracket = type.find('<'); bracket != std::string::npos) {
        type.resize(bracket);
    }
    if (const auto colon = type.rfind(':'); colon != std::string::npos) {
        type = type.substr(colon + 1);
    }
    bool word = true;
    for (char& c : type) {
        if (c == '_') {
            c = ' ';
            word = true;
        } else if (word) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            word = false;
        }
    }
    return type;
}

bool read_box(sdk::Actor player, std::uint32_t identifier, float* box) {
    return identifier == 0
        ? sdk::entity::read_floats(sdk::entity::find_component(player, kShape, kShapeSize), box, 6)
        : sdk::entity::read_floats(sdk::entity::find_component(player, identifier, kShape, kShapeSize), box, 6);
}

float feet_distance(const float* a, const float* b) {
    const float dx = (a[0] + a[3]) * 0.5F - (b[0] + b[3]) * 0.5F;
    const float dy = a[1] - b[1];
    const float dz = (a[2] + a[5]) * 0.5F - (b[2] + b[5]) * 0.5F;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

std::optional<NameTags::Item> read_item(std::uintptr_t stack) {
    NameTags::Item item;
    if (stack == 0 || !sdk::actor::read_stack(stack, item.stack) || item.stack.count <= 0 || item.stack.name.empty()) {
        return std::nullopt;
    }
    for (const auto& [id, level] : sdk::actor::stack_enchants(stack)) {
        for (const auto& [shown, letter] : kShownEnchants) {
            if (id == shown) {
                item.enchants.push_back(std::string(1, letter) +
                                        (level > 99 ? std::string("99+") : std::to_string(level)));
                break;
            }
        }
    }
    item.stackable = item.stack.max_damage <= 0;
    return item;
}

// "+" we hit harder, "=" even, "-" they do: weapon damage plus the armour each side wears
std::string strength_label(const NameTags& tags, std::uintptr_t player, std::uint32_t self, std::uint32_t target) {
    const double theirs = targeting::weapon_value(player, target) + targeting::armor_value(player, target);
    double ours = targeting::weapon_value(player, self);
    if (tags.calculate_effects()) {
        // the amplifier, not the level, scales it: strength I counts as nothing, like the original
        if (const auto strength = sdk::actor::effect(sdk::Actor::from_address(player), static_cast<sdk::actor::Effect>(kStrength));
            strength && strength->duration > 0) {
            ours *= 1.375 * strength->amplifier;
        }
    }
    ours += targeting::armor_value(player, self);
    if (ours > theirs) {
        return section('a') + "+";
    }
    if (ours < theirs) {
        return section('c') + "-";
    }
    return section('e') + "=";
}

// the friend's alias gets the colour code that sat before their name in the server's tag, unless friends are recoloured
std::string friend_label(std::string_view tag, const client::friends::Friend& entry, bool recolor) {
    std::string label = client::friends::shown_name(entry);
    if (recolor) {
        return label;
    }
    const std::size_t at = tag.find(label);
    for (std::size_t index = at == std::string_view::npos ? 0 : at; index > 0 && index != std::string_view::npos;
         --index) {
        if (tag.substr(index, kSection.size()) == kSection && index + kSection.size() < tag.size()) {
            return section(tag[index + kSection.size()]) + label;
        }
    }
    return label;
}

std::string health_text(sdk::Actor actor) {
    const auto health = sdk::actor::attribute(actor, sdk::actor::Attribute::health);
    if (!health || health->max <= 0.0F) {
        return {};
    }
    const float hearts = health->current / 2.0F;
    const double percent = 100.0 * hearts / (health->max / 2.0F);
    const char color = percent > 75.0 ? '2' : percent > 50.0 ? 'e' : percent > 25.0 ? '6' : '4';
    return " " + section(color) + half_steps(hearts);
}

std::string absorption_text(sdk::Actor actor) {
    const auto absorption = sdk::actor::attribute(actor, sdk::actor::Attribute::absorption);
    return absorption && absorption->current > 0.0F ? " " + section('6') + half_steps(absorption->current)
                                                    : std::string();
}

void build(const NameTags& tags, std::uintptr_t player, std::uint32_t self, const targeting::Target& target,
           std::uintptr_t actor, bool is_player, const Options& options, NameTags::Shown& tag) {
    const auto actor_ref = sdk::Actor::from_address(actor);
    const auto player_ref = sdk::Actor::from_address(player);
    const std::string server_tag = sdk::actor::name_tag(actor_ref);
    const std::string shown_name = server_tag.empty() ? type_name(actor) : server_tag;
    std::string text = section('a') + section('r') + shown_name;
    const auto settings = client::friends::settings();
    std::optional<client::friends::Friend> friend_entry;
    if (is_player) {
        friend_entry = client::friends::find_friend(server_tag);
        if (friend_entry) {
            text = friend_label(server_tag, *friend_entry, settings.recolor_visuals);
        }
    }
    if (options.distance) {
        text = section('a') + "[" + section('f') + std::to_string(static_cast<int>(tag.distance)) + section('a') + "]" +
            section('r') + " " + text;
    }
    if (is_player && sdk::actor::is_creative(actor_ref)) {
        text = section('a') + "[C] " + section('r') + text;
    }
    // bedrock servers never send another player's health or absorption, so players skip both
    if (options.health && !is_player) {
        text += health_text(actor_ref);
    }
    if (options.effects && !is_player) {
        text += absorption_text(actor_ref);
    }
    if (options.strength) {
        text += " " + strength_label(tags, player, self, target.identifier);
    }
    tag.text = text;

    const bool sneaking = sdk::actor::has_flag(player_ref, target.identifier, sdk::actor::flag::sneaking);
    tag.background = sneaking ? IM_COL32(115, 0, 4, 128) : IM_COL32(20, 20, 20, 128);
    tag.border = tag.background;
    ImU32 color = IM_COL32(255, 255, 255, 255);
    if (settings.recolor_visuals) {
        if (is_player && (targeting::is_teammate(player, target) || friend_entry)) {
            color = IM_COL32(0x42, 0x86, 0xF4, 255);
            tag.border = IM_COL32(36, 255, 255, 64);
        }
        if (friend_entry) {
            color = ImGui::ColorConvertFloat4ToU32(
                {settings.color[0], settings.color[1], settings.color[2], settings.color[3]});
            tag.border = color;
        }
    }
    if (murder_finder::is_murderer(target.identifier)) {
        color = IM_COL32(0xFF, 0x16, 0x16, 255);
    }
    if (sdk::actor::has_flag(player_ref, target.identifier, sdk::actor::flag::invisible)) {
        color = IM_COL32(0x00, 0xFF, 0xFA, 255);
    }
    tag.text_color = color;

    if (options.effects) {
        tag.effects = sdk::actor::effects(actor_ref);
    }
    if (options.equipment && is_player) {
        tag.held = read_item(targeting::hand_stack(player, target.identifier, 0));
        tag.off_hand = read_item(targeting::hand_stack(player, target.identifier, 1));
        for (int slot = 0; slot < kArmorSlots; ++slot) {
            if (auto piece = read_item(targeting::armor_stack(player, target.identifier, slot))) {
                tag.armor.push_back(std::move(*piece));
            }
        }
        tag.equipment = tag.held || tag.off_hand || !tag.armor.empty();
    }
}

std::vector<NameTags::Shown> collect(const NameTags& tags, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    std::vector<NameTags::Shown> shown;
    float eye[3]{};
    float own_box[6]{};
    std::uint32_t self = 0;
    if (!sdk::entity::read_floats(sdk::entity::find_component(player_ref, kStateVector, kStateVectorSize), eye, 3) ||
        !read_box(player_ref, 0, own_box) || !sdk::entity::read_bytes(player + kContextIdentifier, &self, sizeof(self))) {
        return shown;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    std::unordered_map<std::uint32_t, Cached> seen;
    ++tick;
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (target.identifier == self) {
            continue;
        }
        std::uint64_t runtime_id = 0;
        if (sdk::entity::read_bytes(
                sdk::entity::find_component(player_ref, target.identifier, kRuntimeId, sizeof(runtime_id)), &runtime_id,
                sizeof(runtime_id)) &&
            sdk::network::is_fake_player(runtime_id)) {
            continue;
        }
        const auto cached = cache.find(target.identifier);
        const bool rebuild = cached == cache.end() || (tick + static_cast<int>(target.identifier)) % kRebuildTicks == 0;
        const bool bot = tags.hide_bots() && (rebuild ? targeting::is_bot(player, target, eye) : cached->second.bot);
        if (bot ||
            (tags.ignore_invisibles() &&
             sdk::actor::has_flag(player_ref, target.identifier, sdk::actor::flag::invisible))) {
            seen[target.identifier] = Cached{{}, {}, 0, bot};
            continue;
        }
        float box[6]{};
        if (!targeting::vanilla_box(player, target.identifier, box, box + 3)) {
            continue;
        }
        NameTags::Shown tag;
        tag.distance = feet_distance(box, own_box);
        Options options;
        double max_distance = 0.0;
        if (target.player) {
            if (!tags.players()) {
                continue;
            }
            options = {tags.players_health(), tags.players_distance(), tags.players_effects(), tags.equipment(),
                       tags.strength_indicator()};
            max_distance = tags.players_max_distance();
        } else if (targeting::is_animal(player, target.identifier)) {
            if (!tags.animals()) {
                continue;
            }
            options = {tags.animals_health(), tags.animals_distance(), tags.animals_effects(), false, false};
            max_distance = tags.animals_max_distance();
        } else if (targeting::is_mob(player, target.identifier)) {
            if (!tags.mobs()) {
                continue;
            }
            options = {tags.mobs_health(), tags.mobs_distance(), tags.mobs_effects(), false, false};
            max_distance = tags.mobs_max_distance();
        } else {
            continue;
        }
        if (max_distance != 0.0 && tag.distance > max_distance) {
            continue;
        }
        tag.identifier = target.identifier;
        float state[9]{};
        if (sdk::entity::read_floats(
                sdk::entity::find_component(player_ref, target.identifier, kStateVector, kStateVectorSize), state, 9)) {
            for (int axis = 0; axis < 3; ++axis) {
                tag.position[axis] = state[axis];
                tag.delta[axis] = state[axis] - state[axis + 3];
            }
        }
        for (int axis = 0; axis < 3; ++axis) {
            tag.low[axis] = box[axis];
            tag.high[axis] = box[axis + 3];
        }
        const int whole_distance = static_cast<int>(tag.distance);
        if (rebuild || cached->second.options != options ||
            (options.distance && cached->second.distance != whole_distance)) {
            build(tags, player, self, target, sdk::actor::actor_of(player_ref, target.identifier).address(), target.player, options,
                  tag);
        } else {
            const NameTags::Shown& old = cached->second.tag;
            tag.text = old.text;
            tag.text_color = old.text_color;
            tag.background = old.background;
            tag.border = old.border;
            tag.effects = old.effects;
            tag.equipment = old.equipment;
            tag.held = old.held;
            tag.armor = old.armor;
            tag.off_hand = old.off_hand;
        }
        seen[target.identifier] = Cached{tag, options, whole_distance, false};
        shown.push_back(std::move(tag));
    }
    cache = std::move(seen);
    return shown;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    NameTags* tags = module();
    if (tags == nullptr || player == 0) {
        if (published) {
            if (auto* any = client::feature::Manager::instance().find<NameTags>()) {
                any->publish({});
            }
            published = false;
        }
        cache.clear();
        return;
    }
    const auto now = Clock::now();
    if (now - scanned_at < kTick) {
        return;
    }
    scanned_at = now;
    tags->publish(collect(*tags, player));
    published = true;
}

// our tag replaces the game's own on the players we draw
bool keep_tag(std::uintptr_t tag) {
    const NameTags* tags = module();
    float position[3]{};
    if (tags == nullptr || !sdk::entity::read_floats(tag + name_tag::tag_position, position, 3)) {
        return true;
    }
    const auto actor = sdk::actor::actor_at(position[0], position[2], kTagTolerance);
    std::uint32_t identifier = 0;
    return !actor || !sdk::entity::read_bytes(actor.address() + kContextIdentifier, &identifier, sizeof(identifier)) ||
        !tags->shows(identifier);
}

void install() {
    local_player::listen_turn(&on_turn);
    name_tag::filter_tag(&keep_tag);
}

}

const Registration registration{install};

}
