#include "engine/sdk/world/Block.hpp"

#include "engine/sdk/entity/Lookup.hpp"
#include "engine/abi/String.hpp"
#include "engine/memory/Access.hpp"
#include "engine/abi/Call.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/memory/Image.hpp"

#include <algorithm>
#include <array>
#include <mutex>
#include <cctype>
#include <cstring>
#include <string_view>
#include <type_traits>
#include <utility>

namespace bigtittes::engine::sdk::world {
namespace {

constexpr std::uintptr_t kLocalPlayerClient = layout::Block::LocalPlayerClient;

constexpr std::uintptr_t kMaxHeight = layout::Block::MaxHeight;
constexpr std::uintptr_t kMinHeight = layout::Block::MinHeight;
constexpr std::uintptr_t kGetBlockSlot = 2 * sizeof(std::uintptr_t);
constexpr std::uintptr_t kLegacyBlock = layout::Block::LegacyBlock;
constexpr std::uintptr_t kLegacyName = layout::Block::LegacyName;
constexpr std::size_t kMaxName = 128;
constexpr std::string_view kPassable[]{
    "water",   "lava",          "tallgrass",   "short_grass", "tall_grass",    "fern",    "flower",         "sapling",
    "torch",   "vine",          "web",         "rail",        "button",        "lever",   "pressure_plate", "sign",
    "banner",  "redstone_wire", "dead_bush",   "deadbush",    "mushroom",      "reeds",   "sugar_cane",     "wheat",
    "carrots", "potatoes",      "beetroot",    "snow_layer",  "dandelion",     "poppy",   "rose",           "tulip",
    "orchid",  "allium",        "azure_bluet", "oxeye",       "cornflower",    "lily_of", "seagrass",       "kelp",
    "string",  "tripwire",      "portal",      "light_block", "structure_void"};

struct BlockPos {
    int x;
    int y;
    int z;
};

using BlockSourceGetter = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t);
using BlockGetter = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, const BlockPos*);

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return entity::read_bytes(address, &value, sizeof(value));
}

bool plausible(std::uintptr_t pointer) {
    return pointer > 0x10000 && pointer < 0x7FFFFFFFFFFF && (pointer & 7) == 0;
}

bool in_game_image(std::uintptr_t address) {
    return memory::in_image(address);
}

// a Block state never changes what it is, so whether it blocks movement is read once per state and per thread instead
// of rebuilding its name and scanning the passable list on every query. joining another world can rebuild the block
// palette, so the table starts over whenever the local player changes
struct Solidity {
    std::uintptr_t block = 0;
    bool solid = false;
    bool named = false;
};

constexpr std::size_t kSoliditySlots = 1024;

const Solidity& solidity(LocalPlayer local_player, std::uintptr_t block) {
    thread_local LocalPlayer owner;
    thread_local std::array<Solidity, kSoliditySlots> table{};
    if (owner != local_player) {
        table.fill({});
        owner = local_player;
    }
    Solidity& slot = table[(block >> 4) % kSoliditySlots];
    if (slot.block != block) {
        const std::string name = block_name(block);
        slot = {block, is_solid(name), !name.empty()};
    }
    return slot;
}

bool looks_like_region(std::uintptr_t source) {
    std::uintptr_t table = 0;
    std::uintptr_t get_block = 0;
    std::int16_t low = 0;
    std::int16_t high = 0;
    return plausible(source) && read(source, table) && in_game_image(table) && read(table + kGetBlockSlot, get_block) &&
        in_game_image(get_block) && read(source + kMinHeight, low) && read(source + kMaxHeight, high) &&
        (low & 0xF) == 0 && (high & 0xF) == 0 && high > low && high <= 1024 && low >= -512;
}

namespace direct {

constexpr bool kEnabled = layout::Block::ChunkSource != 0;

void release_shared(std::uintptr_t control) {
    if (control == 0 || __atomic_sub_fetch(reinterpret_cast<std::int32_t*>(control + 8), 1, __ATOMIC_ACQ_REL) != 0)
        return;
    std::uintptr_t table = 0;
    if (!read(control, table))
        return;
    reinterpret_cast<void(BIGTITTES_GAME_CALL*)(std::uintptr_t)>(*reinterpret_cast<std::uintptr_t*>(table))(control);
    if (__atomic_sub_fetch(reinterpret_cast<std::int32_t*>(control + 12), 1, __ATOMIC_ACQ_REL) == 0) {
        reinterpret_cast<void(BIGTITTES_GAME_CALL*)(std::uintptr_t)>(*reinterpret_cast<std::uintptr_t*>(table + 8))(
            control);
    }
}

std::uintptr_t chunk(std::uintptr_t source, int chunk_x, int chunk_z, std::uintptr_t& control) {
    struct ChunkPos {
        int x;
        int z;
    };
    using Getter = void*(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uintptr_t*, const ChunkPos*);
    std::uintptr_t chunk_source = 0, table = 0, getter = 0;
    if (!read(source + layout::Block::ChunkSource, chunk_source) || !plausible(chunk_source) ||
        !read(chunk_source, table) || !in_game_image(table) ||
        !read(table + layout::Block::ChunkSourceGetSlot, getter) || !in_game_image(getter)) {
        return 0;
    }
    const ChunkPos position{chunk_x, chunk_z};
    std::uintptr_t shared[2]{};
    reinterpret_cast<Getter>(getter)(chunk_source, shared, &position);
    std::uint8_t state = 0, client = 0;
    const bool ready = plausible(shared[0]) && read(shared[0] + layout::Block::ChunkState, state) &&
        read(source + layout::Block::ChunkClientFlag, client) && state >= (client == 1 ? 2 : 11);
    if (!ready) {
        release_shared(shared[1]);
        return 0;
    }
    control = shared[1];
    return shared[0];
}

std::uintptr_t air() {
    std::uintptr_t slot = 0, type = 0, block = 0;
    const auto global = memory::resolve<std::uintptr_t>(offsets::BlockTypeRegistry::AirType);
    return global != nullptr && read(reinterpret_cast<std::uintptr_t>(global), slot) && plausible(slot) &&
            read(slot, type) && plausible(type) && read(type + layout::Block::DefaultState, block)
        ? block
        : 0;
}

std::uintptr_t block(detail::ChunkRef& ref, std::uintptr_t source, int low, int high, int x, int y, int z) {
    using Getter = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uint32_t);
    if (y < low || y >= high)
        return air();
    const auto found = ref.get(source, x, z);
    if (found == 0)
        return air();
    const int height = y - low;
    std::uintptr_t begin = 0, end = 0, storage = 0, table = 0, getter = 0;
    if (!read(found + layout::Block::SubChunks, begin) || !read(found + layout::Block::SubChunks + 8, end) ||
        !plausible(begin) || end <= begin || (end - begin) % layout::Block::SubChunkStride != 0)
        return air();
    const auto index = static_cast<std::uintptr_t>(height >> 4);
    if (index >= (end - begin) / layout::Block::SubChunkStride ||
        !read(begin + index * layout::Block::SubChunkStride + layout::Block::SubChunkStorage, storage) ||
        !plausible(storage) || !read(storage, table) || !in_game_image(table) ||
        !read(table + layout::Block::StorageBlockSlot, getter) || !in_game_image(getter)) {
        return air();
    }
    const auto packed = static_cast<std::uint32_t>(((x & 15) << 8) | ((z & 15) << 4) | (height & 15));
    return reinterpret_cast<Getter>(getter)(storage, packed);
}

} // namespace direct

// windows reaches the BlockSource through the player's ClientInstance, 26.52 arm64 through the actor's dimension
std::uintptr_t region_of(LocalPlayer local_player) {
    std::uintptr_t owner = 0;
    std::uintptr_t table = 0;
    std::uintptr_t getter = 0;
    std::uintptr_t slot = layout::Block::ClientRegionSlot;
    if constexpr (layout::Block::Dimension != 0) {
        if (!read(local_player.address() + layout::Block::Dimension, owner)) {
            return 0;
        }
        slot = layout::Block::DimensionRegionSlot;
    } else if (!read(local_player.address() + kLocalPlayerClient, owner)) {
        return 0;
    }
    if (!plausible(owner) || !read(owner, table) || !in_game_image(table) || !read(table + slot, getter) ||
        !in_game_image(getter)) {
        return 0;
    }
    return reinterpret_cast<BlockSourceGetter>(getter)(owner);
}

}

detail::ChunkRef::~ChunkRef() {
    direct::release_shared(control_);
}

std::uintptr_t detail::ChunkRef::get(std::uintptr_t source, int x, int z) {
    const int chunk_x = x >> 4;
    const int chunk_z = z >> 4;
    if (chunk_ != 0 && x_ == chunk_x && z_ == chunk_z)
        return chunk_;
    direct::release_shared(std::exchange(control_, 0));
    x_ = chunk_x;
    z_ = chunk_z;
    chunk_ = direct::chunk(source, chunk_x, chunk_z, control_);
    return chunk_;
}

std::uintptr_t block_at(LocalPlayer local_player, int x, int y, int z) {
    if (!plausible(local_player.address())) {
        return 0;
    }
    const std::uintptr_t source = region_of(local_player);
    std::uintptr_t source_table = 0;
    std::uintptr_t get_block = 0;
    if (!looks_like_region(source) || !read(source, source_table) || !read(source_table + kGetBlockSlot, get_block)) {
        return 0;
    }
    if constexpr (direct::kEnabled) {
        std::int16_t low = 0, high = 0;
        read(source + kMinHeight, low);
        read(source + kMaxHeight, high);
        detail::ChunkRef ref;
        const auto block = direct::block(ref, source, low, high, x, y, z);
        return plausible(block) ? block : 0;
    }
    const BlockPos position{x, y, z};
    const std::uintptr_t block = reinterpret_cast<BlockGetter>(get_block)(source, &position);
    return plausible(block) ? block : 0;
}

BlockReader::BlockReader(LocalPlayer local_player) : local_player_(local_player) {
    if (!plausible(local_player.address()))
        return;
    const auto source = region_of(local_player);
    std::uintptr_t table = 0, getter = 0;
    std::int16_t low = 0, high = 0;
    if (!looks_like_region(source) || !read(source, table) || !read(table + kGetBlockSlot, getter) ||
        !in_game_image(getter) || !read(source + kMinHeight, low) || !read(source + kMaxHeight, high))
        return;
    source_ = source;
    getter_ = getter;
    low_ = low;
    high_ = high;
}

std::uintptr_t BlockReader::block_at(int x, int y, int z) const {
    if (source_ == 0 || y < low_ || y >= high_)
        return 0;
    if constexpr (direct::kEnabled) {
        const auto block = direct::block(chunk_, source_, low_, high_, x, y, z);
        return plausible(block) ? block : 0;
    }
    const BlockPos position{x, y, z};
    const auto block = reinterpret_cast<BlockGetter>(getter_)(source_, &position);
    return plausible(block) ? block : 0;
}

bool set_block(LocalPlayer local_player, int x, int y, int z, std::uintptr_t block) {
    using SetBlock =
        bool(BIGTITTES_GAME_CALL*)(std::uintptr_t, const BlockPos*, std::uintptr_t, int, const void*, const void*);
    if constexpr (layout::Block::SetBlockSlot == 0) {
        return false;
    }
    if (!plausible(local_player.address()) || !plausible(block)) {
        return false;
    }
    const std::uintptr_t source = region_of(local_player);
    std::uintptr_t table = 0;
    std::uintptr_t function = 0;
    if (!looks_like_region(source) || !read(source, table) || !read(table + layout::Block::SetBlockSlot, function) ||
        !memory::in_image(function)) {
        return false;
    }
    const BlockPos position{x, y, z};
    // the last argument is read as a byte-tagged context (checked against 1/3/5) even when nothing places the block, so
    // it gets a zeroed one instead of null; vanilla callers always pass a real pointer there
    alignas(16) static const std::uint8_t context[64]{};
    return reinterpret_cast<SetBlock>(function)(source, &position, block, 0, nullptr, context);
}

namespace {

std::uintptr_t default_state(std::uintptr_t registry, std::uintptr_t name) {
    using Lookup = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uintptr_t, bool);
    if (auto* lookup = memory::resolve<void>(offsets::BlockTypeRegistry::GetDefaultBlockState)) {
        return reinterpret_cast<Lookup>(lookup)(registry, name, false);
    }
    // 26.60 inlined getDefaultBlockState, so go through the name lookup it wrapped and read the type's default
    // state ourselves. the out pair is {BlockType*, Block*}; mode 0 only fills the type
    using ByName = std::uintptr_t*(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uintptr_t*, std::uintptr_t, int, int);
    auto* by_name = memory::resolve<void>(offsets::BlockTypeRegistry::LookupByName);
    if (by_name == nullptr || layout::Block::DefaultState == 0) {
        return 0;
    }
    std::uintptr_t found[2]{};
    reinterpret_cast<ByName>(by_name)(registry, found, name, 0, 0);
    std::uintptr_t block = 0;
    if (!plausible(found[0]) || !read(found[0] + layout::Block::DefaultState, block)) {
        return 0;
    }
    return block;
}

} // namespace

std::uintptr_t invisible_bedrock() {
    static std::uintptr_t cached = 0;
    if (cached != 0) {
        return cached;
    }
    auto* registry = memory::resolve<void>(offsets::BlockTypeRegistry::Instance);
    auto* name = memory::resolve<void>(offsets::BlockTypeRegistry::InvisibleBedrockName);
    if (registry == nullptr || name == nullptr) {
        return 0;
    }
    const std::uintptr_t block =
        default_state(reinterpret_cast<std::uintptr_t>(registry), reinterpret_cast<std::uintptr_t>(name));
    // an unknown name comes back as air; only keep the real thing
    if (plausible(block) && is_solid(block_name(block))) {
        cached = block;
    }
    return cached;
}

std::string block_name(std::uintptr_t block) {
    std::uintptr_t legacy = 0;
    if (!plausible(block) || !read(block + kLegacyBlock, legacy) || !plausible(legacy)) {
        return {};
    }
    return abi::read_string(legacy + kLegacyName, kMaxName);
}

bool visual_shape(std::uintptr_t block, float* out) {
    using Getter = const float*(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uintptr_t, float*);
    std::uintptr_t legacy = 0;
    std::uintptr_t table = 0;
    std::uintptr_t getter = 0;
    if (!plausible(block) || !read(block + kLegacyBlock, legacy) || !plausible(legacy) || !read(legacy, table) ||
        !read(table + layout::Block::VisualShapeSlot, getter) || !in_game_image(getter)) {
        return false;
    }
    float buffer[8]{};
    const float* shape = reinterpret_cast<Getter>(getter)(legacy, block, buffer);
    return shape != nullptr && entity::read_floats(reinterpret_cast<std::uintptr_t>(shape), out, 6);
}

bool is_solid(std::string_view name) {
    const std::size_t colon = name.rfind(':');
    std::string_view bare = colon == std::string_view::npos ? name : name.substr(colon + 1);
    if (bare.starts_with("tile.")) {
        bare.remove_prefix(5);
    }
    // fire has no box either: an anchor blast leaves it all over, and nothing can be placed against it
    if (bare.empty() || bare == "air" || bare.ends_with("_air") || bare == "fire" || bare == "soul_fire") {
        return false;
    }
    for (const std::string_view passable : kPassable) {
        if (name.find(passable) != std::string_view::npos) {
            return false;
        }
    }
    return true;
}

std::string bare_block_name(std::uintptr_t block) {
    std::string name = block_name(block);
    for (const std::string_view prefix : {"tile.", "minecraft:"}) {
        if (name.starts_with(prefix)) {
            name.erase(0, prefix.size());
        }
    }
    return name;
}

bool solid_at(LocalPlayer local_player, int x, int y, int z) {
    const std::uintptr_t block = block_at(local_player, x, y, z);
    return block != 0 && solidity(local_player, block).solid;
}

bool solid_or_unknown_at(LocalPlayer local_player, int x, int y, int z) {
    const std::uintptr_t block = block_at(local_player, x, y, z);
    if (block == 0) {
        return true;
    }
    const Solidity& cached = solidity(local_player, block);
    return !cached.named || cached.solid;
}

bool solid_at(const BlockReader& reader, int x, int y, int z) {
    const std::uintptr_t block = reader.block_at(x, y, z);
    return block != 0 && solidity(reader.local_player(), block).solid;
}

float vanilla_hardness(std::string_view name) {
    struct Entry {
        std::string_view name;
        float value;
    };
    static constexpr Entry kHardness[]{{"obsidian", 50.0F},   {"end_stone", 3.0F},      {"planks", 2.0F},
                                       {"cobblestone", 2.0F}, {"bricks", 2.0F},         {"stone", 1.5F},
                                       {"terracotta", 1.25F}, {"hardened_clay", 1.25F}, {"sandstone", 0.8F},
                                       {"wool", 0.8F},        {"dirt", 0.5F},           {"glass", 0.3F},
                                       {"bed", 0.2F}};
    for (const Entry& entry : kHardness) {
        if (name.find(entry.name) != std::string_view::npos) {
            return entry.value;
        }
    }
    return 1.0F;
}

std::uintptr_t BlockReader::chunk_at(int x, int y, int z) const {
    using ChunkGetter = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, const BlockPos*);
    if (!source_)
        return 0;
    if constexpr (direct::kEnabled)
        return chunk_.get(source_, x, z);
    std::uintptr_t table = 0, getter = 0;
    if (!read(source_, table) || !in_game_image(table) || !read(table + layout::Block::ChunkAtSlot, getter) ||
        !in_game_image(getter))
        return 0;
    const BlockPos position{x, y, z};
    const auto chunk = reinterpret_cast<ChunkGetter>(getter)(source_, &position);
    return plausible(chunk) ? chunk : 0;
}

std::uintptr_t biome_at(LocalPlayer local_player, int x, int y, int z) {
    struct ChunkBlockPos {
        std::uint8_t x;
        std::uint8_t z;
        std::int16_t y;
    };
    using ChunkGetter = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, const BlockPos*);
    using BiomeGetter = std::uintptr_t(BIGTITTES_GAME_CALL*)(std::uintptr_t, const ChunkBlockPos*);
    const std::uintptr_t source = plausible(local_player.address()) ? region_of(local_player) : 0;
    std::uintptr_t table = 0;
    std::uintptr_t chunk_at = 0;
    std::int16_t low = 0;
    std::int16_t high = 0;
    auto* get_biome = memory::resolve<std::remove_pointer_t<BiomeGetter>>(offsets::LevelChunk::GetBiome);
    if (!looks_like_region(source) || !read(source, table) || !read(table + layout::Block::ChunkAtSlot, chunk_at) ||
        !in_game_image(chunk_at) || !read(source + kMinHeight, low) || !read(source + kMaxHeight, high) || y < low ||
        y >= high || get_biome == nullptr) {
        return 0;
    }
    const BlockPos position{x, y, z};
    std::uintptr_t chunk = 0;
    detail::ChunkRef ref;
    if constexpr (direct::kEnabled) {
        chunk = ref.get(source, x, z);
    } else {
        chunk = reinterpret_cast<ChunkGetter>(chunk_at)(source, &position);
    }
    if (!plausible(chunk)) {
        return 0;
    }
    const ChunkBlockPos local{static_cast<std::uint8_t>(x & 15), static_cast<std::uint8_t>(z & 15),
                              static_cast<std::int16_t>(y - low)};
    const std::uintptr_t biome = get_biome(chunk, &local);
    return plausible(biome) ? biome : 0;
}

// 26.52 windows keeps the "minecraft:taiga" id string at Biome + 0x198 (numeric id at + 0x168 on both). arm64's
// std::string is smaller, so the string is found once by looking for the namespaced id around there
std::string biome_name(std::uintptr_t biome) {
    static std::uintptr_t name_offset = 0;
    if (!plausible(biome)) {
        return {};
    }
    const auto readable = [](const std::string& value) {
        if (value.size() < 3 || value.find(':') == std::string::npos) {
            return false;
        }
        return std::all_of(value.begin(), value.end(), [](char c) {
            return c > 32 && c < 127;
        });
    };
    std::string raw;
    if (name_offset != 0) {
        raw = abi::read_string(biome + name_offset, kMaxName);
    } else {
        for (std::uintptr_t offset = 0x170; offset <= 0x1C8; offset += 8) {
            raw = abi::read_string(biome + offset, kMaxName);
            if (readable(raw)) {
                name_offset = offset;
                break;
            }
        }
    }
    if (!readable(raw)) {
        return {};
    }
    std::string name = raw.substr(raw.rfind(':') + 1);
    bool word_start = true;
    for (char& c : name) {
        if (c == '_') {
            c = ' ';
            word_start = true;
        } else {
            c = word_start ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
            word_start = false;
        }
    }
    return name;
}

namespace {
std::mutex biome_mutex;
std::string last_biome;
}

std::string player_biome() {
    std::lock_guard lock(biome_mutex);
    return last_biome;
}

void set_player_biome(std::string name) {
    std::lock_guard lock(biome_mutex);
    last_biome = std::move(name);
}

std::uintptr_t player_region(LocalPlayer local_player) {
    return !local_player ? 0 : region_of(local_player);
}

}
