#include "engine/sdk/entity/Identifier.hpp"
#include "modules/misc/murderFinder/Hook.hpp"

#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/murderFinder/MurderFinder.hpp"
#include "engine/hook/chat/Send.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/packetReceive/PacketReceive.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <mutex>
#include <random>
#include <string>
#include <vector>

namespace bigtittes::engine::hook::impl::murder_finder {
namespace {

using client::feature::impl::misc::MurderFinder;
using Clock = std::chrono::steady_clock;

constexpr auto kTick = std::chrono::milliseconds(50);
constexpr std::string_view kNamePlaceholder = "%s";

// written on the game thread, read by nametags from the render thread
std::mutex state_mutex;
std::vector<std::uint32_t> murderers;
std::deque<std::string> pending;
std::uintptr_t tracked_player = 0;
std::atomic_bool world_changed{false};
Clock::time_point called_at{};
Clock::time_point ticked_at{};

MurderFinder* module() {
    return client::feature::Manager::instance().enabled<MurderFinder>();
}

// the name tag without colour codes, first line only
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

// round(size * random) clamped to the last entry, so the last message comes up half as often as the others would
std::string pick_message(const MurderFinder& finder, const std::string& name) {
    std::vector<std::string> templates;
    for (const auto& entry : finder.messages().entries()) {
        if (entry.enabled) {
            templates.push_back(entry.name);
        }
    }
    if (templates.empty()) {
        return {};
    }
    static std::mt19937 random{std::random_device{}()};
    const double roll = std::uniform_real_distribution<double>(0.0, 1.0)(random);
    const auto index = std::min(static_cast<std::size_t>(std::lround(static_cast<double>(templates.size()) * roll)),
                                templates.size() - 1);
    std::string message = templates[index];
    for (auto at = message.find(kNamePlaceholder); at != std::string::npos;
         at = message.find(kNamePlaceholder, at + name.size())) {
        message.replace(at, kNamePlaceholder.size(), name);
    }
    return message;
}

void tick(MurderFinder& finder, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (player != tracked_player || world_changed.exchange(false)) {
        murderers.clear();
        pending.clear();
        tracked_player = player;
    }
    const auto now = Clock::now();
    if (!pending.empty() && now - called_at >= std::chrono::milliseconds(static_cast<long long>(finder.delay()))) {
        (void)chat_send::send_message(pending.front());
        pending.pop_front();
        called_at = now;
    }
    const auto self = sdk::entity::identifier_or(sdk::Actor::from_address(player), {}).raw;
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    const std::string items = finder.murderer_items();
    std::vector<std::string> present;
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (!target.player || target.identifier == self) {
            continue;
        }
        const bool known = std::find(murderers.begin(), murderers.end(), target.identifier) != murderers.end();
        const std::string name = known || finder.callout()
            ? clean_name(sdk::actor::name_tag(sdk::actor::actor_of(player_ref, target.identifier)))
            : std::string();
        if (known) {
            present.push_back(name);
            continue;
        }
        sdk::actor::HeldItem held;
        if (!sdk::actor::read_stack(targeting::hand_stack(player, target.identifier, 0), held) || held.count == 0 ||
            !sdk::actor::item_matches(held, -1, items)) {
            continue;
        }
        murderers.push_back(target.identifier);
        present.push_back(clean_name(sdk::actor::name_tag(sdk::actor::actor_of(player_ref, target.identifier))));
        if (finder.callout()) {
            if (std::string message = pick_message(finder, present.back()); !message.empty()) {
                pending.push_back(std::move(message));
            }
        }
    }
    finder.publish(std::move(present));
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    MurderFinder* finder = module();
    std::lock_guard lock(state_mutex);
    if (finder == nullptr || player == 0) {
        murderers.clear();
        pending.clear();
        return;
    }
    const auto now = Clock::now();
    if (now - ticked_at < kTick) {
        return;
    }
    ticked_at = now;
    tick(*finder, player);
}

// a new map comes through a dimension change; the old round's suspects are gone with it
bool on_receive(int id, std::uintptr_t) {
    if (id == packet_receive::change_dimension) {
        world_changed = true;
    }
    return false;
}

void install() {
    local_player::listen_turn(&on_turn);
    packet_receive::listen_receive(&on_receive);
}

}

bool is_murderer(std::uint32_t identifier) {
    std::lock_guard lock(state_mutex);
    return module() != nullptr && std::find(murderers.begin(), murderers.end(), identifier) != murderers.end();
}

const Registration registration{install};

}
