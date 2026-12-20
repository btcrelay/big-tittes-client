#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/antiBot/AntiBot.hpp"
#include "modules/visual/esp/ESP.hpp"
#include "client/friends/Friends.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/nameTag/Render.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/actor/Players.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/network/FakePlayer.hpp"
#include "engine/sdk/world/Block.hpp"
#include "rendering/world/View.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>
#include <optional>
#include <unordered_map>
#include <vector>

namespace bigtittes::engine::hook::impl::esp {
namespace {

using client::feature::impl::visual::ESP;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;

constexpr std::uint32_t kHeadRotation = sdk::entity::type_hash("ActorHeadRotationComponent");
constexpr std::uint32_t kBodyRotation = sdk::entity::type_hash("MobBodyRotationComponent");
// {yaw, previous yaw}
constexpr std::size_t kYawSize = 8;
constexpr std::uint32_t kRuntimeId = sdk::entity::type_hash("RuntimeIDComponent");
constexpr std::uint32_t kPlayer = sdk::entity::type_hash("PlayerComponent");
constexpr std::uint32_t kDead = sdk::entity::type_hash("IsDeadFlagComponent");
constexpr std::string_view kSection = "\xC2\xA7";
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr int kMaxRayCells = 1024;
constexpr float kWorldLimit = 32'000'000.0F;
// a name tag floats right above its player, so it shares the player's drawn x and z
constexpr float kTagTolerance = 0.05F;

Clock::time_point scanned_at{};
// java's limb swing per player, advanced once per tick: the phase grows by the amount, the amount eases toward
// how fast the player is walking
struct Swing {
    float phase = 0.0F;
    float amount = 0.0F;
};
std::unordered_map<std::uint32_t, Swing> swings;
// block states are shared per world, so what one looks like is looked up once per state
struct Shape {
    bool blocks = false;
    float box[6]{};
};
std::unordered_map<std::uintptr_t, Shape> shapes;
// the cells the rays of one scan have asked about: every ray to a player crosses nearly the same cells, so each
// cell's block is looked up once a scan instead of once a ray
std::unordered_map<std::uint64_t, const Shape*> scanned_cells;
// set only while one scan runs, so every ray of that scan reuses the same BlockSource lookup
const sdk::world::BlockReader* scan_reader = nullptr;
bool published = false;

ESP* module() {
    return client::feature::Manager::instance().enabled<ESP>();
}

// the plain name: the name tag without colour codes, first line only
std::string plain_name(std::string_view tag) {
    std::string out;
    for (std::size_t at = 0; at < tag.size() && tag[at] != '\n'; ++at) {
        if (tag.substr(at, kSection.size()) == kSection) {
            at += kSection.size();
            continue;
        }
        out += tag[at];
    }
    return out;
}

ImU32 to_u32(const std::array<float, 4>& color) {
    return ImGui::ColorConvertFloat4ToU32({color[0], color[1], color[2], color[3]});
}

// friend colour, then the team's name colour, then the module's player colour
ImU32 color_of(const ESP& esp, std::string_view tag, bool friend_) {
    if (friend_) {
        if (const auto settings = client::friends::settings(); settings.recolor_visuals) {
            return to_u32(settings.color);
        }
    }
    const auto* anti_bot = client::feature::Manager::instance().find<client::feature::impl::misc::AntiBot>();
    if (anti_bot != nullptr) {
        if (const auto team = anti_bot->visual_team_color(tag)) {
            return to_u32({(*team)[0], (*team)[1], (*team)[2], 1.0F});
        }
    }
    return esp.player_color();
}

// what a cell's block hides: nothing for air, plants and see-through blocks, its drawn box otherwise
const Shape& block_shape(std::uintptr_t player, int x, int y, int z) {
    static const Shape kNothing;
    const std::uintptr_t block =
        scan_reader != nullptr ? scan_reader->block_at(x, y, z) : sdk::world::block_at(sdk::LocalPlayer::from_address(player), x, y, z);
    if (block == 0) {
        return kNothing;
    }
    if (const auto found = shapes.find(block); found != shapes.end()) {
        return found->second;
    }
    std::string name = sdk::world::block_name(block);
    for (const std::string_view prefix : {"tile.", "minecraft:"}) {
        if (name.starts_with(prefix)) {
            name.erase(0, prefix.size());
        }
    }
    Shape shape;
    // glass and its panes draw see-through, a player behind them is in plain view
    shape.blocks = !name.empty() && name != "air" && sdk::world::is_solid(name) &&
        name.find("glass") == std::string::npos && sdk::world::visual_shape(block, shape.box) &&
        shape.box[3] > shape.box[0] && shape.box[4] > shape.box[1] && shape.box[5] > shape.box[2];
    return shapes.emplace(block, shape).first->second;
}

const Shape& shape_at(std::uintptr_t player, int x, int y, int z) {
    const std::uint64_t key = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x) & 0x1FFFFF) << 42) |
        (static_cast<std::uint64_t>(static_cast<std::uint32_t>(y) & 0x1FFFFF) << 21) |
        (static_cast<std::uint32_t>(z) & 0x1FFFFF);
    if (const auto found = scanned_cells.find(key); found != scanned_cells.end()) {
        return *found->second;
    }
    const Shape& shape = block_shape(player, x, y, z);
    scanned_cells.emplace(key, &shape);
    return shape;
}

// whether the segment from `from` along `direction` (0 to 1) passes through the box
bool crosses(const float* from, const float* direction, const float* low, const float* high) {
    float enter = 0.0F;
    float leave = 1.0F;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(direction[axis]) < 1.0e-7F) {
            if (from[axis] <= low[axis] || from[axis] >= high[axis]) {
                return false;
            }
            continue;
        }
        float near = (low[axis] - from[axis]) / direction[axis];
        float far = (high[axis] - from[axis]) / direction[axis];
        if (near > far) {
            std::swap(near, far);
        }
        enter = std::max(enter, near);
        leave = std::min(leave, far);
        if (enter >= leave) {
            return false;
        }
    }
    return true;
}

// walks the cells on the straight line from the eye to the point and tests each block's real box, so slabs,
// stairs' boxes, carpets and fences only hide what's actually behind them
bool hidden(std::uintptr_t player, const float* eye, const float* point) {
    int cell[3]{};
    int step[3]{};
    float next[3]{};
    float delta[3]{};
    const float direction[3]{point[0] - eye[0], point[1] - eye[1], point[2] - eye[2]};
    for (int axis = 0; axis < 3; ++axis) {
        if (!(std::abs(point[axis]) <= kWorldLimit)) {
            return false;
        }
        cell[axis] = static_cast<int>(std::floor(eye[axis]));
        step[axis] = direction[axis] > 0.0F ? 1 : -1;
        delta[axis] = direction[axis] == 0.0F ? 1.0e30F : std::abs(1.0F / direction[axis]);
        const float boundary = direction[axis] > 0.0F ? static_cast<float>(cell[axis]) + 1.0F - eye[axis]
                                                      : eye[axis] - static_cast<float>(cell[axis]);
        next[axis] = direction[axis] == 0.0F ? 1.0e30F : boundary * delta[axis];
    }
    for (int guard = 0; guard < kMaxRayCells; ++guard) {
        const Shape& shape = shape_at(player, cell[0], cell[1], cell[2]);
        if (shape.blocks) {
            const float low[3]{cell[0] + shape.box[0], cell[1] + shape.box[1], cell[2] + shape.box[2]};
            const float high[3]{cell[0] + shape.box[3], cell[1] + shape.box[4], cell[2] + shape.box[5]};
            if (crosses(eye, direction, low, high)) {
                return true;
            }
        }
        const int axis = next[0] < next[1] ? (next[0] < next[2] ? 0 : 2) : (next[1] < next[2] ? 1 : 2);
        if (next[axis] >= 1.0F) {
            break;
        }
        cell[axis] += step[axis];
        next[axis] += delta[axis];
    }
    return false;
}

// a 3x3x3 grid through the box: all of it in view (or all of it behind blocks) settles every bone piece at once,
// only a body that's partly covered gets the piece by piece rays
std::optional<bool> whole_body(std::uintptr_t player, const float* eye, const float* low, const float* high) {
    int hidden_points = 0;
    int points = 0;
    for (int x = 0; x < 3; ++x) {
        for (int y = 0; y < 3; ++y) {
            for (int z = 0; z < 3; ++z) {
                const float point[3]{low[0] + (high[0] - low[0]) * (0.1F + 0.4F * x),
                                     low[1] + (high[1] - low[1]) * (0.1F + 0.4F * y),
                                     low[2] + (high[2] - low[2]) * (0.1F + 0.4F * z)};
                hidden_points += hidden(player, eye, point) ? 1 : 0;
                ++points;
            }
        }
    }
    if (hidden_points == 0) {
        return false;
    }
    if (hidden_points == points) {
        return true;
    }
    return std::nullopt;
}

void mark_hidden(std::uintptr_t player, const float* eye, ESP::Shown& entry) {
    float shift[3]{};
    const bool interpolated = rendering::world::render_offset(entry.identifier, entry.position, shift);
    float low[3]{};
    float high[3]{};
    for (int axis = 0; axis < 3; ++axis) {
        const float offset = interpolated ? shift[axis] : 0.0F;
        low[axis] = entry.low[axis] + offset;
        high[axis] = entry.high[axis] + offset;
    }
    if (const auto whole = whole_body(player, eye, low, high)) {
        if (*whole) {
            entry.hidden.set();
        } else {
            entry.hidden.reset();
        }
        return;
    }
    float origin[3]{};
    float scale = 0.0F;
    ESP::bone_frame(low, high, origin, scale);
    for (int part = 0; part < ESP::bone_parts; ++part) {
        float corners[8][3]{};
        ESP::bone_corners(entry, origin, scale, part, corners);
        for (int edge = 0; edge < ESP::bone_edges; ++edge) {
            int from = 0;
            int to = 0;
            ESP::bone_edge(edge, from, to);
            for (int piece = 0; piece < ESP::bone_pieces; ++piece) {
                const float along = (static_cast<float>(piece) + 0.5F) / ESP::bone_pieces;
                const float point[3]{corners[from][0] + (corners[to][0] - corners[from][0]) * along,
                                     corners[from][1] + (corners[to][1] - corners[from][1]) * along,
                                     corners[from][2] + (corners[to][2] - corners[from][2]) * along};
                entry.hidden[(part * ESP::bone_edges + edge) * ESP::bone_pieces + piece] = hidden(player, eye, point);
            }
        }
    }
}

std::vector<ESP::Shown> collect(const ESP& esp, std::uintptr_t player, const float* camera_eye) {
    std::vector<ESP::Shown> shown;
    float local_position[3]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(player), kStateVector, kStateVectorSize),
                                 local_position, 3)) {
        return shown;
    }
    // Rotation is optional for the model pose. Enumerate remote players from their player tag.
    std::array<sdk::entity::Found, targeting::max_targets> players{};
    const auto count = sdk::entity::each_with(sdk::Actor::from_address(player), kPlayer, kStateVector, kStateVectorSize, players);
    for (std::size_t index = 0; index < count; ++index) {
        const auto [identifier, component] = players[index];
        if (sdk::entity::has_component(sdk::Actor::from_address(player), identifier, kDead)) {
            continue;
        }
        std::uint64_t runtime_id = 0;
        if (sdk::entity::read_bytes(
                sdk::entity::find_component(sdk::Actor::from_address(player), identifier, kRuntimeId, sizeof(runtime_id)), &runtime_id,
                sizeof(runtime_id)) &&
            sdk::network::is_fake_player(runtime_id)) {
            continue;
        }
        if (!esp.show_invisibles() && targeting::invisible_without_equipment(player, identifier)) {
            continue;
        }
        ESP::Shown entry;
        entry.identifier = identifier;
        float state[9]{};
        if (!sdk::entity::read_floats(component, state, 9) ||
            !std::all_of(state, state + 6, [](float value) { return std::isfinite(value); })) {
            continue;
        }
        for (int axis = 0; axis < 3; ++axis) {
            entry.position[axis] = state[axis];
            entry.delta[axis] = state[axis] - state[axis + 3];
        }
        // ESP adds the HitBoxes expansion itself when asked, so it starts from the real box
        if (!targeting::vanilla_box(player, identifier, entry.low, entry.high)) {
            continue;
        }
        if (esp.hide_bots()) {
            targeting::Target target{identifier};
            target.player = true;
            std::copy_n(entry.position, 3, target.position);
            std::copy_n(entry.low, 3, target.low);
            std::copy_n(entry.high, 3, target.high);
            if (targeting::is_bot(player, target, local_position))
                continue;
        }
        const std::string tag = sdk::actor::name_tag(sdk::actor::actor_of(sdk::Actor::from_address(player), identifier));
        const auto friend_entry = client::friends::find_friend(tag);
        entry.friend_ = friend_entry.has_value();
        entry.name = friend_entry ? client::friends::shown_name(*friend_entry) : plain_name(tag);
        entry.display_name = tag;
        entry.color = color_of(esp, tag, entry.friend_);
        entry.sneaking = sdk::actor::has_flag(sdk::Actor::from_address(player), identifier, sdk::actor::flag::sneaking);
        float rotation[2]{};
        float yaw[2]{};
        if (sdk::entity::read_floats(
                sdk::entity::find_component(sdk::Actor::from_address(player), identifier, kActorRotation, kActorRotationSize), rotation,
                2)) {
            entry.pitch = rotation[0];
            entry.head_yaw = rotation[1];
            entry.body_yaw = rotation[1];
        }
        if (sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(player), identifier, kHeadRotation, kYawSize),
                                     yaw, 1)) {
            entry.head_yaw = yaw[0];
        }
        if (sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(player), identifier, kBodyRotation, kYawSize),
                                     yaw, 1)) {
            entry.body_yaw = yaw[0];
        }
        Swing& swing = swings[identifier];
        const float walked = std::min(std::hypot(entry.delta[0], entry.delta[2]) * 4.0F, 1.0F);
        swing.amount += (walked - swing.amount) * 0.4F;
        swing.phase += swing.amount;
        entry.swing = swing.phase;
        entry.swing_amount = swing.amount;
        if (camera_eye != nullptr) {
            mark_hidden(player, camera_eye, entry);
        }
        shown.push_back(std::move(entry));
    }
    return shown;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    ESP* esp = module();
    if (esp == nullptr || player == 0) {
        if (published) {
            if (auto* any = client::feature::Manager::instance().find<ESP>()) {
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
    // the swing state of players that left goes with them
    if (swings.size() > 256) {
        swings.clear();
    }
    if (shapes.size() > 4096) {
        shapes.clear();
    }
    scanned_cells.clear();
    const auto eye = esp->bones() ? rendering::world::latest_camera_eye(local_player_ref) : std::nullopt;
    const sdk::world::BlockReader reader(eye ? local_player_ref : sdk::LocalPlayer{});
    scan_reader = eye ? &reader : nullptr;
    esp->publish(collect(*esp, player, eye ? eye->position.data() : nullptr), eye);
    scan_reader = nullptr;
    published = true;
}

// with the 2D name on, the game's own tag over an ESP player isn't drawn
bool keep_tag(std::uintptr_t tag) {
    const ESP* esp = module();
    float position[3]{};
    if (esp == nullptr || !esp->replaces_name_tags() ||
        !sdk::entity::read_floats(tag + name_tag::tag_position, position, 3)) {
        return true;
    }
    const auto actor = sdk::actor::actor_at(position[0], position[2], kTagTolerance);
    std::uint32_t identifier = 0;
    return !actor || !sdk::entity::read_bytes(actor.address() + kContextIdentifier, &identifier, sizeof(identifier)) ||
        !esp->shows(identifier);
}

void install() {
    local_player::listen_turn(&on_turn);
    name_tag::filter_tag(&keep_tag);
}

}

const Registration registration{install};

}
