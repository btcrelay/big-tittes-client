#include "engine/sdk/entity/Lookup.hpp"

#include "engine/memory/Access.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/entity/Identifier.hpp"

#include <array>
#include <atomic>
#include <chrono>

namespace bigtittes::engine::sdk::entity {
namespace {

constexpr std::uintptr_t kContextRegistry = layout::Lookup::ContextRegistry;
constexpr std::uintptr_t kContextIdentifier = layout::Lookup::ContextIdentifier;
constexpr std::uintptr_t kBucketsBegin = layout::Lookup::BucketsBegin;
constexpr std::uintptr_t kBucketsEnd = layout::Lookup::BucketsEnd;
constexpr std::uintptr_t kNodesBegin = layout::Lookup::NodesBegin;
constexpr std::uintptr_t kNodesEnd = layout::Lookup::NodesEnd;
constexpr std::uintptr_t kNodeSize = layout::Lookup::NodeSize;
constexpr std::uintptr_t kNodeKey = layout::Lookup::NodeKey;
constexpr std::uintptr_t kNodeStorage = layout::Lookup::NodeStorage;
constexpr std::uintptr_t kSparseBegin = layout::Lookup::SparseBegin;
constexpr std::uintptr_t kSparseEnd = layout::Lookup::SparseEnd;
constexpr std::uintptr_t kPackedPages = layout::Lookup::PackedPages;
constexpr std::uint32_t kEntityMask = layout::Lookup::EntityMask;
static_assert(kEntityMask == Identifier::index_mask);
constexpr std::uint32_t kVersionMask = layout::Lookup::VersionMask;
constexpr int kMaxChain = 64;
constexpr std::uintptr_t kPackedCandidates[] = {0x20, 0x28, 0x30, 0x18};
constexpr std::size_t kStorageSlots = 64;
constexpr std::int64_t kStorageWindowMs = 50;

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return memory::read(address, &value, sizeof(value));
}

bool find_storage(std::uintptr_t registry, std::uint32_t hash, std::uintptr_t& storage) {
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
    std::uintptr_t nodes = 0;
    std::uintptr_t nodes_end = 0;
    if (!read(registry + kBucketsBegin, begin) || !read(registry + kBucketsEnd, end) || end <= begin ||
        !read(registry + kNodesBegin, nodes) || !read(registry + kNodesEnd, nodes_end)) {
        return false;
    }
    const std::uint64_t count = (end - begin) / sizeof(std::uint64_t);
    std::uint64_t index = 0;
    if (!read(begin + (hash & (count - 1)) * sizeof(std::uint64_t), index)) {
        return false;
    }
    for (int step = 0; step < kMaxChain && index != ~std::uint64_t{0}; ++step) {
        const std::uintptr_t node = nodes + index * kNodeSize;
        std::uint32_t key = 0;
        if (node >= nodes_end || !read(node + kNodeKey, key)) {
            return false;
        }
        if (key == hash) {
            return read(node + kNodeStorage, storage) && storage != 0;
        }
        if (!read(node, index)) {
            return false;
        }
    }
    return false;
}

std::int64_t current_window() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count() / kStorageWindowMs;
}

// a component type's storage stays put while its registry lives, and walking the registry to it is most of a lookup's
// reads. each thread keeps the recent ones for one short window: a registry rebuilt on a world change can land on the
// same address, so nothing is trusted for long
bool storage_of(std::uintptr_t registry, std::uint32_t hash, std::uintptr_t& storage) {
    struct Cached {
        std::uintptr_t registry = 0;
        std::uint32_t hash = 0;
        std::uintptr_t storage = 0;
        std::int64_t window = -1;
    };
    thread_local std::array<Cached, kStorageSlots> cache{};
    const std::int64_t window = current_window();
    Cached& slot = cache[(hash ^ (registry >> 4)) % kStorageSlots];
    if (slot.window == window && slot.registry == registry && slot.hash == hash) {
        storage = slot.storage;
        return true;
    }
    if (!find_storage(registry, hash, storage)) {
        return false;
    }
    slot = {registry, hash, storage, window};
    return true;
}

// the storage fields a lookup touches, read once when one storage serves a whole loop
struct Storage {
    std::uintptr_t sparse = 0;
    std::uintptr_t sparse_end = 0;
    std::uintptr_t pages = 0;
};

bool load_sparse(std::uintptr_t storage, Storage& out) {
    return read(storage + kSparseBegin, out.sparse) && read(storage + kSparseEnd, out.sparse_end);
}

bool load(std::uintptr_t storage, Storage& out) {
    return load_sparse(storage, out) && read(storage + kPackedPages, out.pages);
}

bool sparse_index(const Storage& storage, std::uint32_t identifier, std::uint32_t& index) {
    const std::uint32_t entity = identifier & kEntityMask;
    const std::uintptr_t page_index = entity >> 11;
    std::uintptr_t page = 0;
    std::uint32_t entry = 0;
    if (storage.sparse_end < storage.sparse ||
        page_index >= (storage.sparse_end - storage.sparse) / sizeof(std::uintptr_t) ||
        !read(storage.sparse + page_index * sizeof(std::uintptr_t), page) || page == 0 ||
        !read(page + (entity & 0x7FF) * sizeof(std::uint32_t), entry)) {
        return false;
    }
    if ((entry ^ (identifier & kVersionMask)) >= kEntityMask) {
        return false;
    }
    index = entry & kEntityMask;
    return true;
}

bool sparse_index(std::uintptr_t storage, std::uint32_t identifier, std::uint32_t& index) {
    Storage view;
    return load_sparse(storage, view) && sparse_index(view, identifier, index);
}

bool dense_index(Actor actor, std::uint32_t hash, std::uintptr_t& storage, std::uint32_t& index) {
    std::uintptr_t registry = 0;
    std::uint32_t identifier = 0;
    return actor && read(actor.address() + kContextRegistry, registry) && read(actor.address() + kContextIdentifier, identifier) &&
        storage_of(registry, hash, storage) && sparse_index(storage, identifier, index);
}

std::uintptr_t component_in_pages(std::uintptr_t pages, std::uint32_t index, std::size_t size) {
    std::uintptr_t page = 0;
    if (!read(pages + (index >> 7) * sizeof(std::uintptr_t), page) || page == 0) {
        return 0;
    }
    return page + (index & 0x7F) * size;
}

std::uintptr_t component_at(std::uintptr_t storage, std::uint32_t index, std::size_t size) {
    std::uintptr_t pages = 0;
    return read(storage + kPackedPages, pages) ? component_in_pages(pages, index, size) : 0;
}

bool packed_range(std::uintptr_t storage, std::uintptr_t offset, std::uintptr_t& begin, std::uintptr_t& end) {
    return read(storage + offset, begin) && read(storage + offset + 8, end) && end > begin &&
        (end - begin) % sizeof(std::uint32_t) == 0;
}

// entt leaves tombstones in the packed array when entities die (a server transfer kills a lot of them): the index bits
// stay and the version is all ones. the check uses the first live entry and its own position instead of slot 0
bool packed_matches(std::uintptr_t storage, std::uintptr_t begin, std::uintptr_t end) {
    constexpr std::uint32_t kMaxProbe = 4096;
    Storage view;
    if (!load_sparse(storage, view)) {
        return false;
    }
    const std::uint32_t count = static_cast<std::uint32_t>((end - begin) / sizeof(std::uint32_t));
    int checked = 0;
    for (std::uint32_t position = 0; position < count && position < kMaxProbe; ++position) {
        std::uint32_t entity = 0;
        if (!read(begin + position * sizeof(std::uint32_t), entity)) {
            return false;
        }
        if ((entity & kVersionMask) == kVersionMask) {
            continue;
        }
        std::uint32_t index = 0;
        if (sparse_index(view, entity, index) && index == position) {
            return true;
        }
        if (++checked >= 4) {
            return false;
        }
    }
    return false;
}

// every storage shares one layout, so once a candidate offset has been proven it's the answer for the whole build and
// the probe only runs again if it stops looking like a packed array
std::atomic<std::uintptr_t> packed_offset{0};

bool packed_of(std::uintptr_t storage, std::uintptr_t& begin, std::uintptr_t& end) {
    if (const std::uintptr_t known = packed_offset.load(std::memory_order_relaxed);
        known != 0 && packed_range(storage, known, begin, end)) {
        return true;
    }
    for (const std::uintptr_t offset : kPackedCandidates) {
        if (packed_range(storage, offset, begin, end) && packed_matches(storage, begin, end)) {
            packed_offset.store(offset, std::memory_order_relaxed);
            return true;
        }
    }
    return false;
}

}

bool read_bytes(std::uintptr_t address, void* out, std::size_t size) {
    return memory::read(address, out, size);
}

bool write_bytes(std::uintptr_t address, const void* in, std::size_t size) {
    return memory::write(address, in, size);
}

bool read_byte(std::uintptr_t address, std::uint8_t& value) {
    return read(address, value);
}

bool read_floats(std::uintptr_t address, float* values, std::size_t count) {
    return memory::read(address, values, count * sizeof(float));
}

bool has_component(Actor actor, std::uint32_t hash) {
    std::uintptr_t storage = 0;
    std::uint32_t index = 0;
    return dense_index(actor, hash, storage, index);
}

std::uintptr_t find_component(Actor actor, std::uint32_t hash, std::size_t size) {
    std::uintptr_t storage = 0;
    std::uint32_t index = 0;
    return dense_index(actor, hash, storage, index) ? component_at(storage, index, size) : 0;
}

std::uintptr_t find_component(Actor actor, std::uint32_t identifier, std::uint32_t hash, std::size_t size) {
    std::uintptr_t registry = 0;
    std::uintptr_t storage = 0;
    std::uint32_t index = 0;
    if (!actor || !read(actor.address() + kContextRegistry, registry) || !storage_of(registry, hash, storage) ||
        !sparse_index(storage, identifier, index)) {
        return 0;
    }
    return component_at(storage, index, size);
}

bool has_component(Actor actor, std::uint32_t identifier, std::uint32_t hash) {
    std::uintptr_t registry = 0;
    std::uintptr_t storage = 0;
    std::uint32_t index = 0;
    return actor && read(actor.address() + kContextRegistry, registry) && storage_of(registry, hash, storage) &&
        sparse_index(storage, identifier, index);
}

std::size_t each_with(Actor actor, std::uint32_t owner_hash, std::uint32_t hash, std::size_t size,
                      std::span<Found> out) {
    std::uintptr_t registry = 0;
    std::uint32_t self = 0;
    std::uintptr_t owners = 0;
    std::uintptr_t storage = 0;
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
    Storage view;
    if (!actor || !read(actor.address() + kContextRegistry, registry) || !read(actor.address() + kContextIdentifier, self) ||
        !storage_of(registry, owner_hash, owners) || !storage_of(registry, hash, storage) ||
        !packed_of(owners, begin, end) || !load(storage, view)) {
        return 0;
    }
    std::size_t count = 0;
    for (std::uintptr_t cursor = begin; cursor < end && count < out.size(); cursor += sizeof(std::uint32_t)) {
        std::uint32_t identifier = 0;
        std::uint32_t index = 0;
        if (!read(cursor, identifier) || identifier == self || (identifier & kEntityMask) == kEntityMask ||
            !sparse_index(view, identifier, index)) {
            continue;
        }
        if (const std::uintptr_t component = component_in_pages(view.pages, index, size)) {
            out[count++] = {identifier, component};
        }
    }
    return count;
}

std::uint32_t last_with(std::uintptr_t registry, std::uint32_t hash) {
    std::uintptr_t storage = 0;
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
    Storage view;
    if (registry == 0 || !storage_of(registry, hash, storage) || !packed_of(storage, begin, end) ||
        !load_sparse(storage, view)) {
        return kNoEntity;
    }
    constexpr int kMaxBack = 64;
    int walked = 0;
    for (std::uintptr_t cursor = end; cursor > begin && walked < kMaxBack; ++walked) {
        cursor -= sizeof(std::uint32_t);
        std::uint32_t identifier = 0;
        std::uint32_t index = 0;
        if (read(cursor, identifier) && (identifier & kVersionMask) != kVersionMask &&
            sparse_index(view, identifier, index)) {
            return identifier;
        }
    }
    return kNoEntity;
}

std::uintptr_t component_in(std::uintptr_t registry, std::uint32_t identifier, std::uint32_t hash, std::size_t size) {
    std::uintptr_t storage = 0;
    std::uint32_t index = 0;
    if (registry == 0 || identifier == kNoEntity || !storage_of(registry, hash, storage) ||
        !sparse_index(storage, identifier, index)) {
        return 0;
    }
    return component_at(storage, index, size);
}

Identifier identifier_or(Actor actor, Identifier fallback) {
    Identifier identifier;
    if (!actor || !read(actor.address() + kContextIdentifier, identifier.raw)) {
        return fallback;
    }
    return identifier;
}

std::uintptr_t registry_of(Actor actor) {
    std::uintptr_t registry = 0;
    return actor && read(actor.address() + kContextRegistry, registry) ? registry : 0;
}

}
