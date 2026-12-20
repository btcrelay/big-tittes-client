#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/killSay/KillSay.hpp"
#include "engine/hook/chat/Send.hpp"
#include "engine/hook/gameMode/Attack.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/packetReceive/PacketReceive.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace bigtittes::engine::hook::impl::kill_say {
namespace {

using client::feature::impl::misc::KillSay;
using Clock = std::chrono::steady_clock;

constexpr std::uint32_t kRuntimeId = sdk::entity::type_hash("RuntimeIDComponent");
constexpr std::uint32_t kPlayer = sdk::entity::type_hash("PlayerComponent");
constexpr std::uint32_t kIsDead = sdk::entity::type_hash("IsDeadFlagComponent");
using namespace sdk::entity::component;

// servers that respawn on the spot never announce the death. they drop the dead player's entity and add a new one under
// the same name; someone we hit coming back like that, or vanishing, or jumping this far in a tick (a respawn teleport
// on the same entity), counts as the kill
constexpr auto kRespawnWindow = std::chrono::seconds(2);
constexpr float kRespawnJump = 8.0F;
constexpr std::uint8_t kEventDeath = 3;
constexpr std::uint8_t kEventDeathSmoke = 61;
// a death counts as our kill this long after our last hit on it
constexpr auto kKillWindow = std::chrono::seconds(10);
constexpr std::string_view kTargetPlaceholder = "{target}";
// a body stays around through its death animation and keeps taking hits; once counted, the same entity can't be
// killed again for this long
constexpr auto kKillCooldown = std::chrono::seconds(5);

struct Victim {
    std::uint32_t identifier = 0;
    std::uint64_t runtime_id = 0;
    std::string name;
    bool player = false;
    Clock::time_point hit_at{};
    bool has_position = false;
    float position[3]{};
};

struct Pending {
    Clock::time_point send_at{};
    std::string text;
};

std::mutex state_mutex;
std::vector<Victim> victims;
std::vector<Pending> pending;
std::vector<std::pair<std::uint32_t, Clock::time_point>> recent_kills;

KillSay* module() {
    return client::feature::Manager::instance().enabled<KillSay>();
}

// the name tag without colour codes, first line only (servers stack ranks and health under it)
std::string clean_name(std::string tag) {
    if (const auto newline = tag.find('\n'); newline != std::string::npos) {
        tag.erase(newline);
    }
    std::string out;
    for (std::size_t index = 0; index < tag.size(); ++index) {
        // § is two bytes in utf-8, the code character follows it
        if (static_cast<unsigned char>(tag[index]) == 0xC2 && index + 1 < tag.size() &&
            static_cast<unsigned char>(tag[index + 1]) == 0xA7) {
            index += 2;
            continue;
        }
        out += tag[index];
    }
    return out;
}

bool recently_killed(std::uint32_t identifier) {
    const auto now = Clock::now();
    std::erase_if(recent_kills, [&](const auto& kill) {
        return now - kill.second > kKillCooldown;
    });
    return std::any_of(recent_kills.begin(), recent_kills.end(), [&](const auto& kill) {
        return kill.first == identifier;
    });
}

void killed(const KillSay& kill_say, const Victim& victim) {
    if (recently_killed(victim.identifier)) {
        return;
    }
    recent_kills.emplace_back(victim.identifier, Clock::now());
    if (kill_say.players_only() && !victim.player) {
        return;
    }
    std::string text = kill_say.message();
    for (std::size_t at = text.find(kTargetPlaceholder); at != std::string::npos;
         at = text.find(kTargetPlaceholder, at + victim.name.size())) {
        text.replace(at, kTargetPlaceholder.size(), victim.name);
    }
    if (text.empty()) {
        return;
    }
    pending.push_back(
        {Clock::now() +
             std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(kill_say.delay())),
         std::move(text)});
}

// every hit we land: who it was, so their death can be told apart from anyone else's
void on_attack(std::uintptr_t, std::uintptr_t target) {
    const auto target_ref = sdk::Actor::from_address(target);
    if (module() == nullptr || target == 0) {
        return;
    }
    Victim victim;
    // hits on a body already dead aren't a fight
    if (!sdk::entity::read_bytes(target + kContextIdentifier, &victim.identifier, sizeof(victim.identifier)) ||
        sdk::entity::has_component(target_ref, kIsDead)) {
        return;
    }
    (void)sdk::entity::read_bytes(sdk::entity::find_component(target_ref, kRuntimeId, sizeof(victim.runtime_id)),
                                  &victim.runtime_id, sizeof(victim.runtime_id));
    victim.player = sdk::entity::has_component(target_ref, kPlayer);
    victim.name = clean_name(sdk::actor::name_tag(target_ref));
    victim.hit_at = Clock::now();
    std::lock_guard lock(state_mutex);
    if (recently_killed(victim.identifier)) {
        return;
    }
    // keep where they were last seen, a respawn jump is measured from there
    if (const auto known = std::find_if(victims.begin(), victims.end(),
                                        [&](const Victim& old) {
                                            return old.identifier == victim.identifier;
                                        });
        known != victims.end()) {
        victim.has_position = known->has_position;
        std::copy(std::begin(known->position), std::end(known->position), victim.position);
        victims.erase(known);
    }
    victims.push_back(std::move(victim));
}

// the server announcing a death: one of ours if we hit it recently
bool on_receive(int id, std::uintptr_t packet) {
    // a world or map change drops every entity at once, lobby npcs we clicked included; none of that is a kill
    if (id == packet_receive::change_dimension) {
        std::lock_guard lock(state_mutex);
        victims.clear();
        return false;
    }
    if (id != packet_receive::actor_event || packet == 0) {
        return false;
    }
    const KillSay* kill_say = module();
    std::uint8_t event = 0;
    std::uint64_t runtime_id = 0;
    if (kill_say == nullptr || !sdk::entity::read_byte(packet + packet_receive::actor_event_id, event) ||
        (event != kEventDeath && event != kEventDeathSmoke) ||
        !sdk::entity::read_bytes(packet + packet_receive::runtime_id, &runtime_id, sizeof(runtime_id)) ||
        runtime_id == 0) {
        return false;
    }
    std::lock_guard lock(state_mutex);
    const auto victim = std::find_if(victims.begin(), victims.end(), [&](const Victim& known) {
        return known.runtime_id == runtime_id;
    });
    if (victim != victims.end() && Clock::now() - victim->hit_at <= kKillWindow) {
        killed(*kill_say, *victim);
        victims.erase(victim);
    }
    return false;
}

// a victim the client itself already sees dead (some servers never send the death event), and the queued messages
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    const KillSay* kill_say = module();
    std::lock_guard lock(state_mutex);
    if (kill_say == nullptr || player == 0) {
        victims.clear();
        pending.clear();
        recent_kills.clear();
        return;
    }
    const auto now = Clock::now();
    // the players around now, by entity and name, only looked up while someone we hit is being watched
    std::vector<std::pair<std::uint32_t, std::string>> players;
    if (!victims.empty()) {
        std::array<targeting::Target, targeting::max_targets> targets{};
        const std::size_t count = targeting::living(player, targets);
        for (std::size_t index = 0; index < count; ++index) {
            if (targets[index].player) {
                players.emplace_back(
                    targets[index].identifier,
                    clean_name(sdk::actor::name_tag(sdk::actor::actor_of(player_actor, targets[index].identifier))));
            }
        }
    }
    std::erase_if(victims, [&](Victim& victim) {
        if (now - victim.hit_at > kKillWindow) {
            return true;
        }
        if (sdk::entity::has_component(player_actor, victim.identifier, kIsDead)) {
            killed(*kill_say, victim);
            return true;
        }
        const bool fresh = now - victim.hit_at <= kRespawnWindow;
        if (!victim.name.empty() && std::any_of(players.begin(), players.end(), [&](const auto& other) {
                return other.first != victim.identifier && other.second == victim.name;
            })) {
            killed(*kill_say, victim);
            return true;
        }
        float position[3]{};
        const std::uintptr_t actor = sdk::actor::actor_of(player_actor, victim.identifier).address();
        if (actor == 0 ||
            !sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(actor), kStateVector, kStateVectorSize), position,
                                      3)) {
            killed(*kill_say, victim);
            return true;
        }
        if (victim.has_position && fresh &&
            std::hypot(position[0] - victim.position[0], position[1] - victim.position[1],
                       position[2] - victim.position[2]) > kRespawnJump) {
            killed(*kill_say, victim);
            return true;
        }
        victim.has_position = true;
        std::copy(std::begin(position), std::end(position), victim.position);
        return false;
    });
    std::erase_if(pending, [&](const Pending& message) {
        if (now < message.send_at) {
            return false;
        }
        (void)chat_send::send_message(message.text);
        return true;
    });
}

void install() {
    game_mode::listen_attack(&on_attack);
    packet_receive::listen_receive(&on_receive);
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(state_mutex);
    victims.clear();
    pending.clear();
}

}

const Registration registration{install, nullptr, remove};

}
