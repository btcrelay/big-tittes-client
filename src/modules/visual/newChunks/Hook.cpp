#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/packetReceive/PacketReceive.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "modules/Manager.hpp"
#include "modules/visual/newChunks/NewChunks.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

// a chunk the server generates on the spot still has its liquids settling: they start flowing the moment it exists,
// so the server streams their updates right behind the chunk. a chunk saved earlier arrives already settled. only
// flows that land within a few seconds of the chunk showing up count, so a bucket emptied later in an old chunk
// doesn't paint it
namespace bigtittes::engine::hook::impl::new_chunks {
namespace {

using client::feature::impl::visual::NewChunks;
using Clock = std::chrono::steady_clock;

constexpr std::size_t kMaxPending = 8192;
constexpr auto kArrivalWindow = std::chrono::seconds(5);
constexpr auto kScanEvery = std::chrono::milliseconds(250);
constexpr int kFlowsNeeded = 2;
constexpr int kScanRadius = 24;

struct Chunk {
    Clock::time_point arrived{};
    int flows = 0;
    bool marked = false;
};

std::mutex pending_mutex;
std::vector<std::array<std::int32_t, 3>> pending;
std::unordered_map<std::uint64_t, Chunk> chunks;
std::uintptr_t last_player = 0;
Clock::time_point scanned_at{};



std::uint64_t key(int x, int z) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) | static_cast<std::uint32_t>(z);
}

NewChunks* module() {
    return client::feature::Manager::instance().enabled<NewChunks>();
}

// singleplayer: the integrated server generates in this process, so a chunk being made is seen directly, flat worlds
// included. generation threads call this, so it only queues
constexpr std::uint8_t kGenerating = 1;
constexpr std::uint8_t kGenerated = 2;
Detour state_hook;
std::mutex generated_mutex;
std::vector<std::array<std::int32_t, 2>> generated;

bool on_change_state(std::uintptr_t chunk, std::uint8_t from, std::uint8_t to) {
    const bool changed = state_hook.call<bool>(chunk, from, to);
    if (changed && from == kGenerating && to == kGenerated && module() != nullptr) {
        std::array<std::int32_t, 2> position{};
        if (sdk::entity::read_bytes(chunk + layout::LevelChunk::Position, position.data(), sizeof(position))) {
            std::lock_guard lock(generated_mutex);
            if (generated.size() < kMaxPending)
                generated.push_back(position);
        }
    }
    return changed;
}

void queue(std::int32_t x, std::int32_t y, std::int32_t z) {
    if (pending.size() < kMaxPending)
        pending.push_back({x, y, z});
}

void queue_entries(std::uintptr_t vector) {
    std::uintptr_t range[2]{};
    if (!sdk::entity::read_bytes(vector, range, sizeof(range)) || range[0] == 0 || range[1] < range[0])
        return;
    const std::size_t count =
        std::min<std::size_t>((range[1] - range[0]) / packet_receive::sub_chunk_entry, 4096);
    for (std::size_t index = 0; index < count; ++index) {
        std::int32_t position[3]{};
        if (sdk::entity::read_bytes(range[0] + index * packet_receive::sub_chunk_entry, position, sizeof(position)))
            queue(position[0], position[1], position[2]);
    }
}

// the packets still only hold runtime ids here; the positions wait until the blocks are applied and readable
bool on_receive(int id, std::uintptr_t packet) {
    if (id == packet_receive::change_dimension) {
        std::lock_guard lock(pending_mutex);
        pending.clear();
        last_player = 0;
        return false;
    }
    if (module() == nullptr)
        return false;
    std::lock_guard lock(pending_mutex);
    if (id == packet_receive::update_block) {
        std::int32_t position[3]{};
        if (sdk::entity::read_bytes(packet + packet_receive::update_block_position, position, sizeof(position)))
            queue(position[0], position[1], position[2]);
    } else if (id == packet_receive::update_sub_chunk_blocks) {
        queue_entries(packet + packet_receive::sub_chunk_standard);
        queue_entries(packet + packet_receive::sub_chunk_extra);
    }
    return false;
}

// notes when each chunk around the player first becomes readable, which is when the server's copy landed
void scan_arrivals(sdk::Actor player, Clock::time_point now) {
    sdk::actor::View view;
    if (!sdk::actor::read_view(player, view))
        return;
    const int center_x = static_cast<int>(std::floor(view.x)) >> 4;
    const int center_z = static_cast<int>(std::floor(view.z)) >> 4;
    const int y = static_cast<int>(std::floor(view.y));
    sdk::world::BlockReader reader(sdk::LocalPlayer::from_address(player.address()));
    for (int x = center_x - kScanRadius; x <= center_x + kScanRadius; ++x) {
        for (int z = center_z - kScanRadius; z <= center_z + kScanRadius; ++z) {
            const auto packed = key(x, z);
            if (!chunks.contains(packed) && reader.chunk_at(x * 16, y, z * 16) != 0)
                chunks.emplace(packed, Chunk{now});
        }
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    auto* shown = module();
    if (player != last_player) {
        last_player = player;
        chunks.clear();
        if (shown != nullptr)
            shown->clear();
    }
    std::vector<std::array<std::int32_t, 3>> batch;
    {
        std::lock_guard lock(pending_mutex);
        batch.swap(pending);
    }
    std::vector<std::array<std::int32_t, 2>> made;
    {
        std::lock_guard lock(generated_mutex);
        made.swap(generated);
    }
    if (shown == nullptr || player == 0) {
        chunks.clear();
        return;
    }
    for (const auto& position : made)
        shown->mark(position[0], position[1]);
    shown->settle(player);
    const auto now = Clock::now();
    if (now - scanned_at >= kScanEvery) {
        scanned_at = now;
        scan_arrivals(sdk::as_actor(local_player_ref), now);
    }
    for (const auto& position : batch) {
        const std::string name =
            sdk::world::bare_block_name(sdk::world::block_at(local_player_ref, position[0], position[1], position[2]));
        if (name.find("flowing_water") == std::string::npos && name.find("flowing_lava") == std::string::npos)
            continue;
        const int chunk_x = position[0] >> 4;
        const int chunk_z = position[2] >> 4;
        // an update for a chunk the scan hasn't reached yet means it only just arrived
        auto& chunk = chunks.try_emplace(key(chunk_x, chunk_z), Chunk{now}).first->second;
        if (chunk.marked || now - chunk.arrived > kArrivalWindow)
            continue;
        if (++chunk.flows >= kFlowsNeeded) {
            chunk.marked = true;
            shown->mark(chunk_x, chunk_z);
        }
    }
}

void install() {
    packet_receive::listen_receive(&on_receive);
    local_player::listen_turn(&on_turn);
    if (offsets::LevelChunk::ChangeState == 0)
        return;
    if (state_hook) {
        state_hook.enable();
    } else if (auto* site = memory::resolve<void>(offsets::LevelChunk::ChangeState)) {
        state_hook.attach(site, reinterpret_cast<void*>(&on_change_state));
    }
}

void remove() {
    if (state_hook)
        state_hook.disable();
}

}

const Registration registration{install, nullptr, remove};

}
