#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/xRay/XRay.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "modules/misc/xRay/Coordinator.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/abi/Call.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

namespace bigtittes::engine::hook::impl::xray {
namespace {

using client::feature::impl::misc::XRay;

using sdk::entity::component::kStateVector;
using sdk::entity::component::kStateVectorSize;
constexpr std::uint8_t kBlendLayer = 3;
constexpr std::uint16_t kFullBright = 0x0F0F;
constexpr std::uintptr_t kBlockCache = layout::Xray::BlockCache;
constexpr std::uintptr_t kTessellatorColor = layout::Xray::TessellatorColor;
constexpr std::uintptr_t kTessellatorHasColor = layout::Xray::TessellatorHasColor;
constexpr std::uintptr_t kTessellatorColorFormat = layout::Xray::TessellatorColorFormat;
constexpr int kReloadRadius = 256;
constexpr int kUnloadWaitSteps = 300;
constexpr int kReloadBottom = -64;
constexpr int kReloadTop = 320;

struct BlockPos {
    int x;
    int y;
    int z;
};

using AreaChanged = void(BIGTITTES_GAME_CALL*)(void*, void*, const BlockPos*, const BlockPos*);

Detour tessellate_hook;
Detour face_hook;
Detour area_hook;
Detour dirty_hook;
std::atomic<void*> dirty_owner = nullptr;
Detour layer_hook;
Detour light_hook;
Detour layer_at_hook;
Mid vertex_hook;
std::atomic_bool reload_pending = false;

std::atomic<XRay*> active = nullptr;
std::atomic<void*> coordinator = nullptr;
std::atomic<void*> region = nullptr;
// the local player those three were seen with: a new world (every hive game) frees them, calling into a stale one
// crashed in SetDirty
std::atomic<std::uintptr_t> seen_with = 0;
thread_local bool drawing_target = false;
thread_local bool lighting_target = false;

using CachedBlock = void*(BIGTITTES_GAME_CALL*)(void* cache, const BlockPos* position);
CachedBlock cached_block = nullptr;
// targets without a face check hook (arm64 bakes face culling into a mask) hide non-targets from the
// tessellator's own neighbour lookups instead: ore faces next to hidden stone then cull against air
Detour block_hook;
std::atomic<void*> air_block = nullptr;

// recursive original calls bypass the replacement; cave mode also needs a pass-through from outside it
thread_local bool real_neighbours = false;
thread_local int fade_alpha = 255;
// per-block state the face loop hooks read: colour alpha factor, open every face
thread_local float colour_fade = 1.0F;
thread_local bool faces_open = false;

// targets that inline getRenderLayer (arm64 reads BlockType + LegacyRenderLayer) get the blend layer written
// straight into the block type while xray fades, and every original byte back when it stops
constexpr std::uintptr_t kLegacyRenderLayer = layout::Xray::LegacyRenderLayer;
std::mutex layer_mutex;
std::unordered_map<std::uintptr_t, std::uint8_t> patched_layers;
std::atomic_bool layers_changed = false;
// bumped on restore so per-thread "already patched" sets start over
std::atomic<unsigned> layer_generation = 0;

// builder threads only queue layer bytes; the game thread switches them all between rebuilds, because a layer
// that changes mid-build lands geometry in a buffer of the wrong vertex format (stretched quads on 26.52).
// keys are byte addresses: BlockType + LegacyRenderLayer, or a material instance's own layer byte
std::unordered_map<std::uintptr_t, bool> queued_layers;

void queue_layer(std::uintptr_t address) {
    if (address == 0) {
        return;
    }
    thread_local std::unordered_map<std::uintptr_t, unsigned> seen;
    const unsigned generation = layer_generation.load(std::memory_order_acquire);
    if (auto found = seen.find(address); found != seen.end() && found->second == generation) {
        return;
    }
    seen[address] = generation;
    std::lock_guard lock(layer_mutex);
    if (!patched_layers.contains(address) && queued_layers.emplace(address, true).second) {
        layers_changed = true;
    }
}

void blend_layer(void* block) {
    if constexpr (kLegacyRenderLayer == 0) {
        return;
    }
    std::uintptr_t legacy = 0;
    if (sdk::entity::read_bytes(reinterpret_cast<std::uintptr_t>(block) + layout::Block::LegacyBlock, &legacy,
                                sizeof(legacy)) &&
        legacy != 0) {
        queue_layer(legacy + kLegacyRenderLayer);
    }
}

// game thread: apply every queued switch at once, outside any chunk build
bool apply_layers() {
    std::lock_guard lock(layer_mutex);
    bool applied = false;
    for (const auto& [address, unused] : queued_layers) {
        std::uint8_t layer = 0;
        if (patched_layers.contains(address) || !sdk::entity::read_bytes(address, &layer, 1) || layer == kBlendLayer) {
            continue;
        }
        patched_layers.emplace(address, layer);
        sdk::entity::write_bytes(address, &kBlendLayer, 1);
        applied = true;
    }
    queued_layers.clear();
    return applied;
}

void restore_layers() {
    std::lock_guard lock(layer_mutex);
    queued_layers.clear();
    for (const auto& [address, layer] : patched_layers) {
        sdk::entity::write_bytes(address, &layer, 1);
    }
    if (!patched_layers.empty()) {
        patched_layers.clear();
        ++layer_generation;
    }
}

std::mutex cache_mutex;
std::unordered_map<std::uintptr_t, bool> target_cache;
// bumped whenever target_cache is cleared, so per-thread copies know to drop theirs
std::atomic<unsigned> cache_generation = 0;
std::string cache_signature;

bool is_target(XRay& xray, std::uintptr_t block) {
    std::lock_guard lock(cache_mutex);
    const auto found = target_cache.find(block);
    if (found != target_cache.end()) {
        return found->second;
    }
    const bool target = xray.is_target(sdk::world::block_name(block));
    target_cache.emplace(block, target);
    return target;
}

bool exposed(void* block_cache, const BlockPos* position) {
    if (cached_block == nullptr || block_cache == nullptr || position == nullptr) {
        return true;
    }
    static constexpr int offsets[6][3]{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    real_neighbours = true;
    for (const auto& offset : offsets) {
        const BlockPos neighbour{position->x + offset[0], position->y + offset[1], position->z + offset[2]};
        const auto block = reinterpret_cast<std::uintptr_t>(cached_block(block_cache, &neighbour));
        if (block == 0 || !sdk::world::is_solid(sdk::world::block_name(block))) {
            real_neighbours = false;
            return true;
        }
    }
    real_neighbours = false;
    return false;
}

void* hidden_block(void* cache, const BlockPos* position) {
    void* block = block_hook.call<void*>(cache, position);
    XRay* xray = active.load(std::memory_order_acquire);
    if (block == nullptr) {
        return block;
    }
    if (air_block.load(std::memory_order_relaxed) == nullptr) {
        thread_local std::unordered_map<std::uintptr_t, bool> checked;
        const auto key = reinterpret_cast<std::uintptr_t>(block);
        // legacy names read "tile.air" on 26.52 arm64, other builds may carry a namespace instead
        if (checked.emplace(key, true).second) {
            const std::string name = sdk::world::block_name(key);
            if (name == "air" || name == "tile.air" || name.ends_with(":air")) {
                air_block.store(block, std::memory_order_relaxed);
            }
        }
    }
    void* air = air_block.load(std::memory_order_relaxed);
    // a faded block keeps its real neighbours, or every buried stone face would draw
    if (xray == nullptr || air == nullptr || block == air || real_neighbours || fade_alpha < 255) {
        return block;
    }
    // neighbour lookups run millions of times per rebuild, keep them off the shared mutex
    thread_local std::unordered_map<std::uintptr_t, bool> targets;
    thread_local unsigned generation = ~0U;
    if (const unsigned current = cache_generation.load(std::memory_order_acquire); current != generation) {
        targets.clear();
        generation = current;
    }
    const auto key = reinterpret_cast<std::uintptr_t>(block);
    auto found = targets.find(key);
    if (found == targets.end()) {
        found = targets.emplace(key, is_target(*xray, key)).first;
    }
    return found->second ? block : air;
}

// 26.52 iOS leaves reach the blend pass with scaled vertex alpha and still draw solid: their shader reads vertex
// alpha as a foliage marker (the face renderers write 0.0039 for ~37 foliage types), so they're hidden instead
bool fades_unreliably(std::uintptr_t block) {
    thread_local std::unordered_map<std::uintptr_t, bool> known;
    auto found = known.find(block);
    if (found == known.end()) {
        found = known.emplace(block, sdk::world::block_name(block).find("leaves") != std::string::npos).first;
    }
    return found->second;
}

bool tessellate(void* tessellator, void* buffer, void* block, void* position, std::uint64_t extra) {
    XRay* xray = active.load(std::memory_order_acquire);
    if (xray == nullptr) {
        return tessellate_hook.call<bool>(tessellator, buffer, block, position, extra);
    }
    if (!is_target(*xray, reinterpret_cast<std::uintptr_t>(block))) {
        // without a vertex hook there's nothing to fade with, so non-targets are hidden outright
        const int opacity = vertex_hook || kLegacyRenderLayer != 0 ? xray->opacity() : 0;
        if (opacity <= 0 || (kLegacyRenderLayer != 0 && fades_unreliably(reinterpret_cast<std::uintptr_t>(block)))) {
            return false;
        }
        if (kLegacyRenderLayer != 0) {
            blend_layer(block);
        }
        begin_block(std::min(opacity, 254));
        const bool faded = tessellate_hook.call<bool>(tessellator, buffer, block, position, extra);
        end_block();
        return faded;
    }
    if (xray->cave_mode() &&
        !exposed(static_cast<std::uint8_t*>(tessellator) + kBlockCache, static_cast<const BlockPos*>(position))) {
        return false;
    }
    drawing_target = true;
    begin_block(255);
    const bool drawn = tessellate_hook.call<bool>(tessellator, buffer, block, position, extra);
    end_block();
    drawing_target = false;
    return drawn;
}

std::uint8_t render_layer(void* block) {
    const std::uint8_t layer = layer_hook.call<std::uint8_t>(block);
    return active.load(std::memory_order_acquire) == nullptr ? layer : kBlendLayer;
}

std::uint16_t* light(void* tessellator, std::uint16_t* out, const BlockPos* position, void* extra) {
    std::uint16_t* result = light_hook.call<std::uint16_t*>(tessellator, out, position, extra);
    if (lighting_target && out != nullptr) {
        *out = kFullBright;
    }
    return result;
}

std::uint8_t render_layer_at(void* block, void* source, void* position) {
    const std::uint8_t layer = layer_at_hook.call<std::uint8_t>(block, source, position);
    return active.load(std::memory_order_acquire) == nullptr ? layer : kBlendLayer;
}

void mark_color(std::uintptr_t tessellator) {
    if constexpr (kTessellatorColorFormat != 0) {
        auto* format_locked = reinterpret_cast<std::uint8_t*>(tessellator);
        if ((*format_locked & 1) == 0) {
            *reinterpret_cast<std::uint8_t*>(tessellator + kTessellatorColorFormat) = 1;
        }
    }
}

void fade_vertex(Registers& registers) {
    if (registers.arg(0) == 0) {
        return;
    }
    if (lighting_target) {
        auto* color = reinterpret_cast<std::uint32_t*>(registers.arg(0) + kTessellatorColor);
        auto* has_color = reinterpret_cast<std::uint8_t*>(registers.arg(0) + kTessellatorHasColor);
        const std::uint32_t alpha = *has_color != 0 ? (*color & 0xFF000000U) : 0xFF000000U;
        *color = alpha | 0x00FFFFFFU;
        *has_color = 1;
        mark_color(registers.arg(0));
        return;
    }
    if (fade_alpha >= 255) {
        return;
    }
    auto* color = reinterpret_cast<std::uint32_t*>(registers.arg(0) + kTessellatorColor);
    auto* has_color = reinterpret_cast<std::uint8_t*>(registers.arg(0) + kTessellatorHasColor);
    const std::uint32_t current = *has_color != 0 ? *color : 0xFFFFFFFFU;
    const std::uint32_t alpha = std::min<std::uint32_t>(current >> 24, static_cast<std::uint32_t>(fade_alpha));
    *color = (current & 0x00FFFFFFU) | (alpha << 24);
    *has_color = 1;
    mark_color(registers.arg(0));
}

bool should_render_face(void* first, void* second, std::uint64_t face, void* bounds, std::uint64_t extra) {
    if (drawing_target) {
        return true;
    }
    return face_hook.call<bool>(first, second, face, bounds, extra);
}

// drops whatever was captured in another world before anything new is kept or used
void same_world() {
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (seen_with.exchange(player, std::memory_order_acq_rel) != player) {
        dirty_owner.store(nullptr, std::memory_order_release);
        coordinator.store(nullptr, std::memory_order_release);
        region.store(nullptr, std::memory_order_release);
    }
}

void area_changed(void* self, void* source, const BlockPos* min, const BlockPos* max) {
    same_world();
    coordinator.store(self, std::memory_order_release);
    region.store(source, std::memory_order_release);
    area_hook.call<void>(self, source, min, max);
}

void set_dirty(void* self, const BlockPos* min, const BlockPos* max, std::uint64_t flag) {
    same_world();
    dirty_owner.store(self, std::memory_order_release);
    dirty_hook.call<void>(self, min, max, flag);
}

bool reload_chunks();

}

void note_coordinator(void* self) {
    if (self != nullptr) {
        same_world();
        coordinator.store(self, std::memory_order_release);
    }
}

bool is_active() {
    return active.load(std::memory_order_acquire) != nullptr;
}

bool hides(void* block) {
    XRay* xray = active.load(std::memory_order_acquire);
    return xray != nullptr && block != nullptr && !is_target(*xray, reinterpret_cast<std::uintptr_t>(block));
}

int block_alpha(void* block) {
    XRay* xray = active.load(std::memory_order_acquire);
    if (xray == nullptr || block == nullptr || is_target(*xray, reinterpret_cast<std::uintptr_t>(block))) {
        return 255;
    }
    // fading needs the blend layer; without a layer to switch, non-targets are hidden outright
    const int opacity = kLegacyRenderLayer != 0 ? std::min(xray->opacity(), 254) : 0;
    if (opacity <= 0 || fades_unreliably(reinterpret_cast<std::uintptr_t>(block))) {
        return -1;
    }
    blend_layer(block);
    return opacity;
}

void begin_block(int alpha) {
    const bool on = active.load(std::memory_order_acquire) != nullptr;
    // only targets open every face; faded blocks keep the game's culling so the terrain reads as one
    // translucent surface instead of dozens of stacked faces that darken the ores behind them
    faces_open = on && alpha >= 255;
    if (alpha >= 255) {
        lighting_target = on;
    } else {
        fade_alpha = alpha;
        colour_fade = static_cast<float>(alpha) / 255.0F;
    }
}

void end_block() {
    lighting_target = false;
    fade_alpha = 255;
    colour_fade = 1.0F;
    faces_open = false;
}

void queue_layer_byte(std::uintptr_t address) {
    queue_layer(address);
}

float block_colour_fade() {
    return colour_fade;
}

bool block_faces_open() {
    return faces_open;
}

void request_rebuild() {
    reload_pending = true;
}

namespace {

void on_game_thread(sdk::LocalPlayer, float*) {
    if (reload_pending.load() && reload_chunks()) {
        reload_pending = false;
    }
}

std::string signature_of(XRay& xray) {
    static constexpr std::string_view probes[]{"coal_ore",      "gold_ore",     "iron_ore",   "diamond_ore",
                                               "emerald_ore",   "lapis_ore",    "gold_block", "iron_block",
                                               "diamond_block", "emerald_block"};
    std::string signature(1, xray.cave_mode() ? 'c' : '-');
    for (const auto probe : probes) {
        signature.push_back(xray.is_target(probe) ? '1' : '0');
    }
    return signature;
}

bool reload_chunks() {
    float position[3]{};
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (player == 0 ||
        !sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(player), kStateVector, kStateVectorSize), position, 3)) {
        return false;
    }
    same_world();
    const int x = static_cast<int>(std::floor(position[0]));
    const int z = static_cast<int>(std::floor(position[2]));
    const BlockPos min{x - kReloadRadius, kReloadBottom, z - kReloadRadius};
    const BlockPos max{x + kReloadRadius, kReloadTop, z + kReloadRadius};
    if (void* owner = dirty_owner.load(std::memory_order_acquire)) {
        dirty_hook.call<void>(owner, &min, &max, std::uint64_t{0});
        return true;
    }
    void* self = coordinator.load(std::memory_order_acquire);
    void* source = region.load(std::memory_order_acquire);
    if (source == nullptr) {
        // no area change seen yet: any BlockSource of the player's dimension satisfies onAreaChanged
        source = reinterpret_cast<void*>(sdk::world::player_region(sdk::LocalPlayer::from_address(player)));
    }
    if (self == nullptr || source == nullptr) {
        return false;
    }
    area_hook.call<void>(self, source, &min, &max);
    return true;
}

void tick() {
    auto* xray = client::feature::Manager::instance().find<XRay>();
    if (xray == nullptr) {
        return;
    }
    bool reload = xray->take_reload();
    if (xray->is_enabled()) {
        std::string signature = signature_of(*xray);
        std::lock_guard lock(cache_mutex);
        signature.push_back(static_cast<char>(xray->opacity()));
        if (signature != cache_signature) {
            cache_signature = signature;
            target_cache.clear();
            ++cache_generation;
            restore_layers();
            reload = true;
        }
    }
    active.store(xray->is_enabled() ? xray : nullptr, std::memory_order_release);
    if (!xray->is_enabled()) {
        restore_layers();
    }
    // the builder buckets blocks by layer before tessellating, so blocks switched mid-rebuild need one more pass
    static auto layers_at = std::chrono::steady_clock::now();
    if (layers_changed.load() && std::chrono::steady_clock::now() - layers_at > std::chrono::milliseconds(750)) {
        layers_at = std::chrono::steady_clock::now();
        layers_changed = false;
        if (xray->is_enabled() && apply_layers()) {
            reload = true;
        }
    }
    // every chunk-building hook (and the per-vertex one, which also runs for everything drawn each frame) costs a trip
    // through the hook even when xray is off, so they only stay live while it is on
    static bool hooks_live = true;
    if (xray->is_enabled() != hooks_live) {
        hooks_live = xray->is_enabled();
        for (Detour* hook : {&face_hook, &tessellate_hook, &layer_hook, &block_hook, &light_hook, &layer_at_hook}) {
            if (*hook) {
                hooks_live ? hook->enable() : hook->disable();
            }
        }
        if (vertex_hook) {
            hooks_live ? vertex_hook.enable() : vertex_hook.disable();
        }
    }
    if (reload) {
        reload_pending = true;
    }
}

void install() {
    if (tessellate_hook) {
        return;
    }
    auto* tessellate_site = memory::resolve<void>(offsets::BlockTessellator::TessellateInWorld);
    auto* face_site = memory::resolve<void>(offsets::FaceCheck::ShouldRender);
    auto* area_site = memory::resolve<void>(offsets::RenderChunkCoordinator::OnAreaChanged);
    auto* block_site = memory::resolve<void>(offsets::BlockTessellator::GetBlock);
    if (tessellate_site == nullptr || area_site == nullptr || (face_site == nullptr && block_site == nullptr)) {
        return;
    }
    area_hook.attach(area_site, reinterpret_cast<void*>(&area_changed));
    if (auto* dirty_site = memory::resolve<void>(offsets::RenderChunkCoordinator::SetDirty)) {
        dirty_hook.attach(dirty_site, reinterpret_cast<void*>(&set_dirty));
    }
    local_player::listen_turn(on_game_thread);
    if (face_site != nullptr) {
        face_hook.attach(face_site, reinterpret_cast<void*>(&should_render_face));
    }
    tessellate_hook.attach(tessellate_site, reinterpret_cast<void*>(&tessellate));
    if (auto* layer_site = memory::resolve<void>(offsets::Block::GetRenderLayer)) {
        layer_hook.attach(layer_site, reinterpret_cast<void*>(&render_layer));
    }
    cached_block = reinterpret_cast<CachedBlock>(block_site);
    if (face_site == nullptr && block_site != nullptr &&
        block_hook.attach(block_site, reinterpret_cast<void*>(&hidden_block))) {
        // cave mode must see the real neighbours, not the hidden ones
        cached_block = reinterpret_cast<CachedBlock>(block_hook.original());
    }
    if (auto* light_site = memory::resolve<void>(offsets::BlockTessellator::Light)) {
        light_hook.attach(light_site, reinterpret_cast<void*>(&light));
    }
    if (auto* layer_at_site = memory::resolve<void>(offsets::Block::GetRenderLayerAt)) {
        layer_at_hook.attach(layer_at_site, reinterpret_cast<void*>(&render_layer_at));
    }
    if (auto* vertex_site = memory::resolve<void>(offsets::Tessellator::Vertex)) {
        vertex_hook.attach<fade_vertex>(vertex_site);
    }
}

void remove() {
    const bool was_active = active.exchange(nullptr, std::memory_order_acq_rel) != nullptr;
    if (was_active) {
        {
            std::lock_guard lock(cache_mutex);
            target_cache.clear();
            ++cache_generation;
        }
        reload_pending = true;
        for (int waited = 0; reload_pending.load() && waited < kUnloadWaitSteps; ++waited) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    restore_layers();
    vertex_hook.detach();
    light_hook.detach();
    layer_at_hook.detach();
    layer_hook.detach();
    tessellate_hook.detach();
    block_hook.detach();
    face_hook.detach();
    dirty_hook.detach();
    area_hook.detach();
}

}

const Registration registration{install, tick, remove};

}
