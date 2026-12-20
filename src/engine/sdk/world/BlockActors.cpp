#include "engine/sdk/world/BlockActors.hpp"

#include "engine/memory/Access.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "engine/sdk/world/Block.hpp"

#include <cmath>
#include <functional>

namespace bigtittes::engine::sdk::world {
namespace {

constexpr int kMaxActorsPerChunk = 4096;
constexpr std::uint8_t kBedType = 27;

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return address > 0x10000 && memory::read(address, &value, sizeof(value));
}

bool is_storage(std::uint8_t type) {
    switch (static_cast<StorageType>(type)) {
    case StorageType::furnace:
    case StorageType::chest:
    case StorageType::dispenser:
    case StorageType::dropper:
    case StorageType::hopper:
    case StorageType::ender_chest:
        return true;
    }
    return false;
}

void add(LocalPlayer local_player, std::uintptr_t actor, std::vector<Storage>& out) {
    std::int32_t position[3]{};
    std::uint8_t type = 0;
    if (!read(actor + layout::BlockActors::Position, position) || !read(actor + layout::BlockActors::Type, type) ||
        !is_storage(type)) {
        return;
    }
    Storage storage{position[0], position[1], position[2], static_cast<StorageType>(type)};
    if (storage.type == StorageType::chest || storage.type == StorageType::ender_chest) {
        read(actor + layout::BlockActors::ChestOpenness, storage.openness);
        if (!std::isfinite(storage.openness) || storage.openness < 0.0F || storage.openness > 1.0F) {
            storage.openness = 0.0F;
        }
    }
    if (storage.type == StorageType::chest) {
        storage.trapped = block_name(block_at(local_player, storage.x, storage.y, storage.z)).find("trapped_chest") !=
            std::string::npos;
    }
    out.push_back(storage);
}

void each_in_chunk(std::uintptr_t chunk, const std::function<void(std::uintptr_t)>& visit) {
    const std::uintptr_t map = chunk + layout::BlockActors::ChunkActors;
    std::uintptr_t node = 0;
    std::uintptr_t end = 0;
    if constexpr (layout::BlockActors::CircularList) {
        if (!read(map, end) || !read(end, node)) {
            return;
        }
    } else if (!read(map + 0x10, node)) {
        return;
    }
    for (int count = 0; node != 0 && node != end && count < kMaxActorsPerChunk; ++count) {
        std::uintptr_t actor = 0;
        if (read(node + layout::BlockActors::NodeActor, actor)) {
            visit(actor);
        }
        if (!read(node, node)) {
            break;
        }
    }
}

// every block actor in the loaded chunks within `radius` chunks of the player
void each_actor(LocalPlayer local_player, int radius, const std::function<void(std::uintptr_t)>& visit) {
    const auto status = actor::local_status();
    if (!status.valid) {
        return;
    }
    const int x = static_cast<int>(std::floor(status.x));
    const int y = static_cast<int>(std::floor(status.y));
    const int z = static_cast<int>(std::floor(status.z));
    const BlockReader reader(local_player);
    for (int dx = -radius; dx <= radius; ++dx) {
        for (int dz = -radius; dz <= radius; ++dz) {
            if (const std::uintptr_t chunk = reader.chunk_at(x + dx * 16, y, z + dz * 16)) {
                each_in_chunk(chunk, visit);
            }
        }
    }
}

}

void collect_storage(LocalPlayer local_player, int radius, std::vector<Storage>& out) {
    out.clear();
    each_actor(local_player, radius, [&](std::uintptr_t actor) {
        add(local_player, actor, out);
    });
}

void collect_beds(LocalPlayer local_player, int radius, std::vector<BedHalf>& out) {
    out.clear();
    each_actor(local_player, radius, [&](std::uintptr_t actor) {
        std::int32_t position[3]{};
        std::uint8_t type = 0;
        if (read(actor + layout::BlockActors::Position, position) && read(actor + layout::BlockActors::Type, type) &&
            type == kBedType) {
            out.push_back({position[0], position[1], position[2]});
        }
    });
}

}
