#include "engine/sdk/actor/Players.hpp"

#include <chrono>
#include <cmath>
#include <mutex>

namespace bigtittes::engine::sdk::actor {
namespace {

std::mutex players_mutex;
std::array<Seen, max_seen_players> building{};
std::size_t building_count = 0;
std::array<Seen, max_seen_players> published{};
std::size_t published_count = 0;

using Clock = std::chrono::steady_clock;
constexpr auto kRecentLifetime = std::chrono::milliseconds(300);

struct Recent {
    Seen player;
    Clock::time_point at;
};

std::array<Recent, max_seen_players> recent{};
std::size_t recent_count = 0;

void remember(const Seen& player, Clock::time_point now) {
    for (std::size_t index = 0; index < recent_count; ++index) {
        if (recent[index].player.actor == player.actor) {
            recent[index] = {player, now};
            return;
        }
    }
    if (recent_count < recent.size()) {
        recent[recent_count++] = {player, now};
    }
}

}

void begin_seen_frame() {
    std::lock_guard lock(players_mutex);
    published = building;
    published_count = building_count;
    building_count = 0;

    const auto now = Clock::now();
    for (std::size_t index = 0; index < published_count; ++index) {
        remember(published[index], now);
    }
    std::size_t kept = 0;
    for (std::size_t index = 0; index < recent_count; ++index) {
        if (now - recent[index].at <= kRecentLifetime) {
            recent[kept++] = recent[index];
        }
    }
    recent_count = kept;
}

void record_seen_player(const Seen& player) {
    std::lock_guard lock(players_mutex);
    for (std::size_t index = 0; index < building_count; ++index) {
        if (building[index].actor == player.actor) {
            building[index] = player;
            return;
        }
    }
    if (building_count < building.size()) {
        building[building_count++] = player;
    }
}

Actor actor_at(float x, float z, float tolerance) {
    std::lock_guard lock(players_mutex);
    for (const auto* list : {&building, &published}) {
        const std::size_t count = list == &building ? building_count : published_count;
        for (std::size_t index = 0; index < count; ++index) {
            const Seen& player = (*list)[index];
            if (std::abs(player.x - x) <= tolerance && std::abs(player.z - z) <= tolerance) {
                return player.actor;
            }
        }
    }
    return {};
}

bool shift_at(float x, float z, float tolerance, float& shift_x, float& shift_z) {
    std::lock_guard lock(players_mutex);
    for (const auto* list : {&building, &published}) {
        const std::size_t count = list == &building ? building_count : published_count;
        for (std::size_t index = 0; index < count; ++index) {
            const Seen& player = (*list)[index];
            if (std::abs(player.x - x) <= tolerance && std::abs(player.z - z) <= tolerance) {
                shift_x = player.shift_x;
                shift_z = player.shift_z;
                return true;
            }
        }
    }
    return false;
}

std::size_t seen_players(std::array<Seen, max_seen_players>& out) {
    std::lock_guard lock(players_mutex);
    for (std::size_t index = 0; index < recent_count; ++index) {
        out[index] = recent[index].player;
    }
    return recent_count;
}

}
