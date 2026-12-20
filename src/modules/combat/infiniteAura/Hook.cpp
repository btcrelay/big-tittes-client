#include "engine/sdk/entity/Identifier.hpp"
#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/infiniteAura/InfiniteAura.hpp"
#include "modules/combat/killaura/Killaura.hpp"
#include "modules/combat/tpAura/TpAura.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/packetSend/PacketSend.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Attack.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "rendering/Overlay.hpp"
#include "engine/math/Angle.hpp"
#include "engine/math/Random.hpp"
#include "rendering/ui/Notification.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace bigtittes::engine::hook::impl::infinite_aura {
namespace {

using client::feature::impl::combat::InfiniteAura;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;
// the reference's flight: a movement packet every block, each claiming 3 ticks, until within 1.5 of the spot 0.65
// under the target's eye and 1.5 along z from it
constexpr double kPacketStep = 1.0;
constexpr std::uint64_t kTicksPerStep = 3;
constexpr double kArriveDistance = 1.5;
constexpr double kVerticalOffset = -0.65;
constexpr double kForwardOffset = 1.5;
constexpr double kMinimumReach = 20.0;
// a step count past this is a target we'd never reach in one go
constexpr int kMaxSteps = 20000;
constexpr float kRadians = logic::kDegreesPerRadian;
// the template packet: the smallest recent one (no item use or block actions riding along), replaced once this old
constexpr auto kTemplateMaxAge = std::chrono::seconds(1);

// what a movement packet carried on the wire, read back off the packet object right after it was written
struct Written {
    float rotation[2]{};
    float position[3]{};
    float delta[3]{};
    std::uint64_t tick = 0;
};

struct Template {
    packet_send::Outgoing packet;
    Written fields;
    Clock::time_point at{};
};

std::mutex state_mutex;
std::optional<Written> written;
std::optional<Template> movement_template;
// after a flight the server is ahead in ticks; every later input continues from there, like the reference
bool rebased = false;
std::uint64_t wire_tick = 0;
std::uint64_t last_real_tick = 0;
std::uintptr_t rebased_packet = 0;
std::uint64_t original_tick = 0;
std::uintptr_t rebased_player = 0;

bool running = false;
Clock::time_point next_attack{};

InfiniteAura* module() {
    return client::feature::Manager::instance().enabled<InfiniteAura>();
}

std::mt19937& engine() {
    std::mt19937& generator = logic::random_engine();
    return generator;
}

std::string varint(std::uint64_t value) {
    std::string out;
    do {
        std::uint8_t byte = value & 0x7F;
        value >>= 7;
        if (value != 0) {
            byte |= 0x80;
        }
        out.push_back(static_cast<char>(byte));
    } while (value != 0);
    return out;
}

std::optional<std::uint64_t> read_varint(const std::string& data, std::size_t start, std::size_t end) {
    std::uint64_t value = 0;
    int shift = 0;
    for (std::size_t index = start; index < end; ++index, shift += 7) {
        const auto byte = static_cast<std::uint8_t>(data[index]);
        value |= static_cast<std::uint64_t>(byte & 0x7F) << shift;
        if ((byte & 0x80) == 0) {
            return index + 1 == end ? std::optional<std::uint64_t>(value) : std::nullopt;
        }
    }
    return std::nullopt;
}

// where the template's fields sit in its bytes, found by their values: position, rotation right before it, and the
// tick as the varint that ends where the delta starts
struct Layout {
    std::size_t rotation = 0;
    std::size_t position = 0;
    std::size_t tick = 0;
    std::size_t delta = 0;
};

std::optional<Layout> locate(const Template& movement) {
    const std::string& data = movement.packet.data;
    const std::string position(reinterpret_cast<const char*>(movement.fields.position),
                               sizeof(movement.fields.position));
    const std::string delta(reinterpret_cast<const char*>(movement.fields.delta), sizeof(movement.fields.delta));
    const std::size_t at = data.find(position);
    if (at == std::string::npos || at < 8) {
        return std::nullopt;
    }
    for (std::size_t found = data.find(delta, at + position.size()); found != std::string::npos;
         found = data.find(delta, found + 1)) {
        for (std::size_t start = found > 10 ? found - 10 : 0; start < found; ++start) {
            if (read_varint(data, start, found) == movement.fields.tick) {
                return Layout{at - 8, at, start, found};
            }
        }
    }
    return std::nullopt;
}

packet_send::Outgoing craft(const Template& movement, const Layout& layout, const double* position,
                            const double* previous, const std::optional<std::array<float, 2>>& rotation,
                            std::uint64_t tick) {
    const std::string& data = movement.packet.data;
    const float rotation_bytes[2]{rotation ? (*rotation)[0] : movement.fields.rotation[0],
                                  rotation ? (*rotation)[1] : movement.fields.rotation[1]};
    const float position_bytes[3]{static_cast<float>(position[0]), static_cast<float>(position[1]),
                                  static_cast<float>(position[2])};
    const float delta_bytes[3]{static_cast<float>(position[0] - previous[0]),
                               static_cast<float>(position[1] - previous[1]),
                               static_cast<float>(position[2] - previous[2])};
    packet_send::Outgoing out = movement.packet;
    out.data = data.substr(0, layout.rotation);
    out.data.append(reinterpret_cast<const char*>(rotation_bytes), sizeof(rotation_bytes));
    out.data.append(reinterpret_cast<const char*>(position_bytes), sizeof(position_bytes));
    out.data.append(data, layout.position + sizeof(position_bytes),
                    layout.tick - (layout.position + sizeof(position_bytes)));
    out.data.append(varint(tick));
    out.data.append(reinterpret_cast<const char*>(delta_bytes), sizeof(delta_bytes));
    out.data.append(data, layout.delta + sizeof(delta_bytes), std::string::npos);
    return out;
}

std::array<float, 2> look_at(const double* from, const targeting::Target& target) {
    const double dx = (target.low[0] + target.high[0]) * 0.5 - from[0];
    const double dy = (target.low[1] + target.high[1]) * 0.5 - from[1];
    const double dz = (target.low[2] + target.high[2]) * 0.5 - from[2];
    return {static_cast<float>(-std::atan2(dy, std::hypot(dx, dz)) * kRadians),
            static_cast<float>(std::atan2(-dx, dz) * kRadians)};
}

// one packet a block from where we are to the spot, ticks 3 apart; false when there's no template to build them from
bool fly(const Template& movement, const Layout& layout, double* current, const double* destination,
         std::uint64_t& tick, const targeting::Target& target, bool aim) {
    for (int step = 0; step < kMaxSteps; ++step) {
        const double delta[3]{destination[0] - current[0], destination[1] - current[1], destination[2] - current[2]};
        const double distance = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);
        if (distance < kArriveDistance) {
            return true;
        }
        const double length = std::min(kPacketStep, distance);
        const double previous[3]{current[0], current[1], current[2]};
        for (int axis = 0; axis < 3; ++axis) {
            current[axis] += delta[axis] * length / distance;
        }
        tick += kTicksPerStep;
        const auto rotation = aim ? std::optional<std::array<float, 2>>(look_at(current, target)) : std::nullopt;
        packet_send::resend(craft(movement, layout, current, previous, rotation, tick));
    }
    return false;
}

const targeting::Target* nearest_target(const InfiniteAura& aura, std::uintptr_t player, const float* eye, double reach,
                                        const std::array<targeting::Target, targeting::max_targets>& targets,
                                        std::size_t count) {
    const std::uint32_t self = sdk::entity::identifier_or(sdk::Actor::from_address(player), {}).raw;
    const targeting::Target* best = nullptr;
    double best_distance = reach * reach;
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (target.identifier == self || targeting::is_friend(player, target.identifier) ||
            !targeting::allowed(player, target, aura.target_filter(), eye)) {
            continue;
        }
        const double dx = target.position[0] - eye[0];
        const double dy = target.position[1] - eye[1];
        const double dz = target.position[2] - eye[2];
        if (const double distance = dx * dx + dy * dy + dz * dz; distance <= best_distance) {
            best_distance = distance;
            best = &target;
        }
    }
    return best;
}

// the attack: fly over, hit, fly back, all as movement packets the game never made; our own player never moves
void strike(const InfiniteAura& aura, std::uintptr_t player, const targeting::Target& target) {
    const auto player_ref = sdk::Actor::from_address(player);
    std::lock_guard lock(state_mutex);
    if (!movement_template || !written || Clock::now() - movement_template->at > kTemplateMaxAge * 5) {
        return;
    }
    const auto layout = locate(*movement_template);
    if (!layout) {
        return;
    }
    double home[3]{written->position[0], written->position[1], written->position[2]};
    double current[3]{home[0], home[1], home[2]};
    const double destination[3]{target.position[0], target.position[1] + kVerticalOffset,
                                target.position[2] + kForwardOffset};
    std::uint64_t tick = std::max(rebased ? wire_tick : 0, last_real_tick);
    const bool there = fly(*movement_template, *layout, current, destination, tick, target, aura.aim());
    if (there) {
        if (const std::uintptr_t actor = sdk::actor::actor_of(player_ref, target.identifier).address(); actor != 0) {
            sdk::actor::attack(player_ref, sdk::Actor::from_address(actor), target.position);
            sdk::actor::swing(player_ref);
        }
    }
    (void)fly(*movement_template, *layout, current, home, tick, target, aura.aim());
    wire_tick = tick;
    rebased = true;
}

// once rebased, keep the movement tick aligned with the server's
void on_write(std::uintptr_t packet) {
    std::lock_guard lock(state_mutex);
    rebased_packet = 0;
    std::uint64_t tick = 0;
    if (packet == 0 || !sdk::entity::read_bytes(packet + auth_input::client_tick, &tick, sizeof(tick)) || tick == 0) {
        return;
    }
    last_real_tick = tick;
    if (!rebased) {
        wire_tick = tick;
        return;
    }
    const std::uint64_t next = ++wire_tick;
    rebased_packet = packet;
    original_tick = tick;
    sdk::entity::write_bytes(packet + auth_input::client_tick, &next, sizeof(next));
}

// after it's written: what went on the wire is remembered for the template, and the game keeps its own tick
void on_written(std::uintptr_t packet) {
    std::lock_guard lock(state_mutex);
    if (packet == 0) {
        return;
    }
    Written fields;
    if (sdk::entity::read_floats(packet + auth_input::rotation, fields.rotation, 2) &&
        sdk::entity::read_floats(packet + auth_input::position, fields.position, 3) &&
        sdk::entity::read_floats(packet + auth_input::delta, fields.delta, 3) &&
        sdk::entity::read_bytes(packet + auth_input::client_tick, &fields.tick, sizeof(fields.tick))) {
        written = fields;
    }
    if (rebased_packet == packet) {
        sdk::entity::write_bytes(packet + auth_input::client_tick, &original_tick, sizeof(original_tick));
        rebased_packet = 0;
    }
}

// the serialized movement packet right after it was written: kept as the template when it's the leanest lately
bool on_send(const packet_send::Outgoing& packet) {
    if (packet.id != packet_send::player_auth_input) {
        return false;
    }
    std::lock_guard lock(state_mutex);
    if (!written) {
        return false;
    }
    const auto now = Clock::now();
    if (!movement_template || packet.data.size() <= movement_template->packet.data.size() ||
        now - movement_template->at > kTemplateMaxAge) {
        movement_template = Template{packet, *written, now};
    }
    return false;
}

double fluctuated_cps(int cps) {
    return std::clamp(cps + std::uniform_real_distribution<double>(-1.0, 1.0)(engine()), 1.0, 255.0);
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    // a new world starts its ticks over; the rebase from the last one doesn't carry
    if (player != rebased_player) {
        std::lock_guard lock(state_mutex);
        rebased_player = player;
        rebased = false;
        movement_template.reset();
        written.reset();
    }
    InfiniteAura* aura = module();
    if (aura == nullptr || player == 0) {
        running = false;
        return;
    }
    if (!running) {
        running = true;
        next_attack = {};
        // the reference won't share the fight with KillAura or TPAura
        auto* kill_aura = client::feature::Manager::instance().find<client::feature::impl::combat::Killaura>();
        auto* tp_aura = client::feature::Manager::instance().find<client::feature::impl::combat::TpAura>();
        if ((kill_aura != nullptr && kill_aura->is_enabled()) || (tp_aura != nullptr && tp_aura->is_enabled())) {
            rendering::ui::notification::push(rendering::ui::notification::Kind::warning, "InfiniteAura",
                                              "Disable KillAura and TPAura first.", 3.0F);
            running = false;
            aura->set_enabled(false);
            return;
        }
    }
    if (aura->limit_to_items() && !sdk::actor::held_matches(player_actor, aura->allowed_items())) {
        return;
    }
    float eye[3]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player_actor, kStateVector, kStateVectorSize), eye, 3)) {
        return;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    const targeting::Target* target =
        nearest_target(*aura, player, eye, std::max(aura->reach(), kMinimumReach), targets, count);
    if (target == nullptr) {
        return;
    }
    // aim without silent: the camera itself follows the target
    float rotation[2]{};
    if (aura->aim() && !aura->silent_aim() && delta != nullptr &&
        sdk::entity::read_floats(sdk::entity::find_component(player_actor, kActorRotation, kActorRotationSize), rotation,
                                 2)) {
        const double from[3]{eye[0], eye[1], eye[2]};
        const auto look = look_at(from, *target);
        delta[1] += static_cast<float>(std::remainder(look[1] - rotation[1], 360.0F));
        delta[0] -= look[0] - rotation[0];
    }
    const auto now = Clock::now();
    if (now < next_attack) {
        return;
    }
    strike(*aura, player, *target);
    next_attack = Clock::now() +
        std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / fluctuated_cps(aura->cps())));
}

void install() {
    auth_input::listen_write(&on_write);
    auth_input::listen_written(&on_written);
    packet_send::listen_send(&on_send);
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
