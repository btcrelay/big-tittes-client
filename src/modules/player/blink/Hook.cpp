#include "modules/player/blink/Hook.hpp"

#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/player/blink/Blink.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/incoming/Hold.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/packetSend/PacketSend.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/network/FakePlayer.hpp"
#include "engine/sdk/world/PlayerList.hpp"
#include "engine/sdk/world/Session.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace bigtittes::engine::hook::impl::blink {
namespace {

using client::feature::impl::player::Blink;

using namespace sdk::entity::component;
constexpr float kRadians = logic::kRadiansPerDegree;

// sends come from the game thread and the network thread both; held, trail and choked are only touched under this
std::recursive_mutex held_mutex;
std::deque<packet_send::Outgoing> held;
std::vector<std::array<float, 3>> trail;
std::uintptr_t held_player = 0;
int choked = 0;

using Clock = std::chrono::steady_clock;
constexpr auto kFakeRetry = std::chrono::milliseconds(250);
std::atomic<std::uint64_t> fake_refresh{0};

struct FakePose {
    std::array<float, 3> position{};
    float pitch = 0.0F;
    float yaw = 0.0F;
    float height = 0.0F;
};

struct FakeState {
    std::uintptr_t player = 0;
    std::uint64_t refresh = 0;
    std::optional<FakePose> pending;
    Clock::time_point retry_at{};
};

FakeState fake;

Blink* module() {
    return client::feature::Manager::instance().find<Blink>();
}

bool active() {
    const Blink* blink = module();
    return blink != nullptr && blink->is_enabled() && sdk::actor::local_player();
}

bool feet(sdk::Actor player, std::array<float, 3>& out, float& yaw, float* height = nullptr) {
    float box[6]{};
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kShape, kShapeSize), box, 6) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return false;
    }
    out = {(box[0] + box[3]) * 0.5F, box[1], (box[2] + box[5]) * 0.5F};
    yaw = rotation[1];
    if (height != nullptr) {
        *height = box[4] - box[1];
    }
    return true;
}

bool moving(sdk::Actor player) {
    float state[9]{};
    return sdk::entity::read_floats(sdk::entity::find_component(player, kStateVector, kStateVectorSize), state, 9) &&
        (state[6] != 0.0F || state[8] != 0.0F);
}

// every 5th movement tick while blinking drops a crumb, alternating 0.2 to either side of the path
void drop_crumb(std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    static int ticks = 0;
    std::array<float, 3> at{};
    float yaw = 0.0F;
    if (++ticks % 5 != 0 || !moving(player_ref) || !feet(player_ref, at, yaw)) {
        return;
    }
    const float side = ticks % 2 == 0 ? -0.2F : 0.2F;
    at[0] += side * std::cos(yaw * kRadians);
    at[2] += side * std::sin(yaw * kRadians);
    trail.push_back(at);
}

void publish() {
    if (Blink* blink = module()) {
        blink->publish(choked, trail);
    }
}

// held packets go out in order, ahead of whatever comes next
void flush() {
    for (const packet_send::Outgoing& packet : held) {
        packet_send::resend(packet);
    }
    held.clear();
    choked = 0;
    trail.clear();
    publish();
}

bool on_send(const packet_send::Outgoing& packet) {
    std::lock_guard lock(held_mutex);
    const std::uintptr_t player = sdk::actor::local_player().address();
    // a different world: what was held belonged to a connection that's gone
    if (player != held_player) {
        held.clear();
        choked = 0;
        trail.clear();
        held_player = player;
    }
    if (!active()) {
        if (!held.empty()) {
            flush();
        }
        return false;
    }
    Blink* blink = module();
    held.push_back(packet);
    ++choked;
    // auto send empties the queue and keeps blinking from here, the fake moves along
    if (blink->auto_send() && blink->send_threshold() > 0 && choked >= blink->send_threshold()) {
        flush();
        if (blink->spawn_fake()) {
            fake_refresh.fetch_add(1, std::memory_order_relaxed);
        }
        return true;
    }
    publish();
    return true;
}

// The fake is a local actor. Keep its lifetime on the client thread, outside packet serialization.
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    Blink* blink = module();
    if (!local_player_ref || blink == nullptr || !blink->is_enabled() || !blink->spawn_fake()) {
        if (blink != nullptr && fake.player != 0) {
            blink->clear_local_fake();
        }
        fake = {};
        sdk::network::remove_fake_player();
        return;
    }

    const auto now = Clock::now();
    const auto refresh = fake_refresh.load(std::memory_order_relaxed);
    if (fake.player != player || fake.refresh != refresh) {
        FakePose pose;
        if (!feet(player_actor, pose.position, pose.yaw, &pose.height) ||
            !sdk::entity::read_floats(sdk::entity::find_component(player_actor, kActorRotation, kActorRotationSize),
                                      &pose.pitch, 1)) {
            return;
        }
        fake = {player, refresh, pose, now};
    }
    if (fake.pending && now >= fake.retry_at) {
        const auto& pose = *fake.pending;
        const std::string name = sdk::actor::name_tag(player_actor);
        if (sdk::world::world_kind(local_player_ref) == sdk::world::WorldKind::local) {
            const auto entries = sdk::world::player_list(local_player_ref, true);
            std::shared_ptr<const sdk::world::PlayerSkin> skin;
            for (const auto& entry : entries) {
                if (entry.name == name || entries.size() == 1) {
                    skin = entry.skin;
                    break;
                }
            }
            const float height = std::isfinite(pose.height) && pose.height > 0.0F && pose.height < 3.0F
                ? pose.height : 1.8F;
            blink->show_local_fake(local_player_ref, pose.position, height, pose.pitch, pose.yaw, std::move(skin));
            fake.pending.reset();
        } else if (sdk::network::spawn_fake_player(name, pose.position, pose.pitch, pose.yaw)) {
            blink->clear_local_fake();
            fake.pending.reset();
        } else {
            fake.retry_at = now + kFakeRetry;
        }
    }
}

void on_tick(std::uintptr_t) {
    // Singleplayer also serializes inputs on other threads.
    if (!local_player::on_game_thread()) {
        return;
    }
    const std::uintptr_t player = sdk::actor::local_player().address();
    const Blink* blink = module();
    std::lock_guard lock(held_mutex);
    if (player != 0 && player == held_player && !held.empty() && blink != nullptr && blink->breadcrumbs()) {
        drop_crumb(player);
    }
}

bool hold_incoming(int, std::uintptr_t) {
    const Blink* blink = module();
    return blink != nullptr && blink->bi_directional() && holding();
}

void install() {
    local_player::listen_turn(&on_turn);
    auth_input::listen_write(&on_tick);
    incoming::add_policy(&hold_incoming);
    packet_send::listen_send(&on_send);
}

}

// still holding after a disable until the queue is flushed, so fakelag keeps its hands off those packets
bool holding() {
    std::lock_guard lock(held_mutex);
    return active() || !held.empty();
}

const Registration registration{install, nullptr, nullptr};

}
