#include "modules/hud/replay/Recorder.hpp"
#include "modules/hud/replay/Editor.hpp"

#include "engine/abi/String.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/gameMode/Attack.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Options.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/sdk/world/Hit.hpp"
#include "engine/sdk/network/FakePlayer.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <mutex>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace bigtittes::replay {
namespace {

namespace actor = engine::sdk::actor;
namespace entity = engine::sdk::entity;
namespace world = engine::sdk::world;
namespace targeting = engine::hook::targeting;
using Clock = std::chrono::steady_clock;
constexpr auto kSampleInterval = std::chrono::milliseconds(50);
constexpr auto kWorldTimeout = std::chrono::seconds(1);
constexpr auto kFrameInterval = std::chrono::milliseconds(1000 / kFootageRate);
constexpr auto kTerrainBudget = std::chrono::microseconds(1250);
constexpr auto kActorOwner = entity::type_hash("ActorOwnerComponent");
constexpr auto kPlayer = entity::type_hash("PlayerComponent");
constexpr auto kItem = entity::type_hash("ItemActorFlagComponent");
constexpr auto kRuntimeId = entity::type_hash("RuntimeIDComponent");
constexpr auto kUniqueId = entity::type_hash("ActorUniqueIDComponent");

struct BlockSample {
    Material material;
    std::uint16_t name;
};

struct LiveTile {
    Tile base;
    std::array<Material, kTileCells> current{};
    std::array<std::uint16_t, kTileCells> current_names{};
    Time sampled = 0;
};

struct Scan {
    Tile tile;
    int index = 0;
    int known = 0;
    bool pending = false;
};

struct Recording {
    std::uint64_t session = 0;
    std::uintptr_t region = 0;
    std::uintptr_t registry = 0;
    Clock::time_point sampled;
    Time last_expiry = 0;
    std::deque<Frame> frames;
    std::deque<Change> changes;
    std::deque<Marker> markers;
    std::deque<SoundEvent> sounds;
    std::deque<ParticleEvent> particles;
    std::deque<ActorEvent> actor_events;
    std::deque<AnimationEvent> animations;
    std::deque<FootageFrame> footage;
    std::size_t footage_bytes = 0;
    std::unordered_map<Cell, LiveTile, CellHash> terrain;
    std::unordered_map<std::uintptr_t, BlockSample> palette;
    std::vector<std::string> block_names;
    std::unordered_map<std::string, std::uint16_t> block_ids;
    std::vector<Cell> candidates;
    Cell centre;
    Scan scan;
    std::optional<Cell> last_hit;
    bool grounded = false;
};

std::atomic_bool enabled{false};
std::atomic_bool alive{false};
std::atomic_bool wants_marker{false};
std::atomic<Time> length_ms{60000};
std::mutex mutex;
Recording record;
std::uint64_t next_session = 0;

struct FootageClock {
    std::uint64_t session = 0;
    std::uintptr_t client = 0;
    std::uintptr_t renderer = 0;
    Clock::time_point updated;
    Clock::duration elapsed{};
    bool paused = false;

    Time advance(Clock::time_point now) {
        const auto since_update = now - updated;
        if (since_update > Clock::duration::zero()) {
            elapsed += paused || since_update >= kWorldTimeout
                ? std::min(since_update, Clock::duration(kFrameInterval))
                : since_update;
            updated = now;
        }
        paused = false;
        return static_cast<Time>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
    }
};

std::mutex footage_clock_mutex;
FootageClock footage_clock;

bool studio_visible() {
    return rendering::is_menu_visible() && editor::is_open();
}

std::uintptr_t level_renderer(std::uintptr_t client) {
    std::uintptr_t renderer = 0;
    // The client clears this pointer before tearing down the level on disconnect.
    return client != 0 && layout::Camera::ClientCamera != 0 &&
        entity::read_bytes(client + layout::Camera::ClientCamera, &renderer, sizeof(renderer)) ? renderer : 0;
}

void pause_clock() {
    std::lock_guard lock(footage_clock_mutex);
    footage_clock.paused = true;
    alive.store(false, std::memory_order_relaxed);
}

Cell block_of(Vec3 position) {
    return {static_cast<int>(std::floor(position.x)), static_cast<int>(std::floor(position.y)),
            static_cast<int>(std::floor(position.z))};
}

std::optional<BlockSample> block(const world::BlockReader& reader, Cell at) {
    const auto address = reader.block_at(at.x, at.y, at.z);
    if (!address)
        return std::nullopt;
    if (const auto found = record.palette.find(address); found != record.palette.end())
        return found->second;
    auto name = world::block_name(address);
    if (name.empty())
        return std::nullopt;
    if (name.starts_with("tile."))
        name.erase(0, 5);
    const auto separator = name.find(':');
    const auto material = material_of(separator == std::string::npos ? std::string_view(name)
                                                                     : std::string_view(name).substr(separator + 1));
    if (separator == std::string::npos)
        name.insert(0, "minecraft:");
    std::uint16_t id = 0;
    if (const auto found = record.block_ids.find(name); found != record.block_ids.end()) {
        id = found->second;
    } else if (record.block_names.size() < kMaxBlockNames) {
        record.block_names.push_back(name);
        id = static_cast<std::uint16_t>(record.block_names.size());
        record.block_ids.emplace(std::move(name), id);
    }
    if (record.palette.size() >= 4096)
        record.palette.clear();
    const BlockSample sample{material, id};
    record.palette.emplace(address, sample);
    return sample;
}

void mark(Time time, MarkerKind kind, std::string name) {
    if (record.markers.size() == kMaxMarkers)
        record.markers.pop_front();
    record.markers.push_back({time, kind, std::move(name)});
}

void apply_old_change(const Change& change) {
    const auto found = record.terrain.find(change.tile);
    if (found != record.terrain.end()) {
        found->second.base.blocks[change.cell] = change.material;
        found->second.base.block_names[change.cell] = change.block_name;
    }
}

void update_cell(LiveTile& tile, int index, BlockSample block, Time time) {
    if (tile.current[index] == block.material && tile.current_names[index] == block.name)
        return;
    if (record.changes.size() == kMaxChanges) {
        apply_old_change(record.changes.front());
        record.changes.pop_front();
    }
    tile.current[index] = block.material;
    tile.current_names[index] = block.name;
    record.changes.push_back({time, tile.base.key, static_cast<std::uint16_t>(index), block.material, block.name});
}

void inspect_hit(std::uintptr_t player, const world::BlockReader& reader, Time time) {
    world::Hit hit;
    const bool found = world::hit_result(engine::sdk::LocalPlayer::from_address(player), hit) && hit.block;
    auto inspect = [&](Cell at) {
        const auto tile = record.terrain.find(tile_of(at));
        if (tile == record.terrain.end())
            return;
        const int index = cell_index(at);
        if (auto latest = block(reader, at); latest && (latest->material != tile->second.current[index] ||
                                                       latest->name != tile->second.current_names[index])) {
            update_cell(tile->second, index, *latest, time);
            if (record.markers.empty() || time - record.markers.back().time >= 120)
                mark(time, MarkerKind::block, latest->material == Material::air ? "Block broken" : "Block changed");
        }
    };
    if (record.last_hit)
        inspect(*record.last_hit);
    if (!found) {
        record.last_hit.reset();
        return;
    }
    const Cell at{hit.x, hit.y, hit.z};
    if (record.last_hit != at)
        inspect(at);
    static constexpr Cell kFaces[]{{0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}};
    if (hit.face >= 0 && hit.face < 6) {
        const Cell face = kFaces[hit.face];
        inspect({at.x + face.x, at.y + face.y, at.z + face.z});
    }
    record.last_hit = at;
}

void arrange(Cell centre) {
    record.centre = centre;
    record.candidates.clear();
    for (int y = -2; y <= 2; ++y) {
        for (int z = -4; z <= 4; ++z) {
            for (int x = -4; x <= 4; ++x)
                record.candidates.push_back({centre.x + x, centre.y + y, centre.z + z});
        }
    }
    const auto rank = [centre](Cell tile) {
        const int x = tile.x - centre.x, y = tile.y - centre.y, z = tile.z - centre.z;
        return std::tuple{x * x + z * z + 4 * y * y, y, z, x};
    };
    std::ranges::sort(record.candidates, {}, rank);
}

bool begin_scan(Time time) {
    Cell target{};
    bool found = false;
    for (const Cell key : record.candidates) {
        const auto saved = record.terrain.find(key);
        if ((saved == record.terrain.end() && record.terrain.size() < kMaxTiles) ||
            (saved != record.terrain.end() && time - saved->second.sampled >= 3000)) {
            target = key;
            found = true;
            break;
        }
    }
    if (!found)
        return false;
    record.scan = {.tile = Tile{.key = target}, .pending = true};
    if (const auto saved = record.terrain.find(target); saved != record.terrain.end()) {
        record.scan.tile.blocks = saved->second.current;
        record.scan.tile.block_names = saved->second.current_names;
    }
    return true;
}

void record_terrain(const world::BlockReader& reader, Cell centre, Time time, Clock::time_point deadline) {
    if (record.candidates.empty() || centre != record.centre)
        arrange(centre);
    if (!record.scan.pending && !begin_scan(time))
        return;

    auto& scan = record.scan;
    for (; scan.index < kTileCells; ++scan.index) {
        if (scan.index % 16 == 0 && Clock::now() >= deadline)
            return;
        if (const auto material = block(reader, cell_at(scan.tile.key, scan.index))) {
            scan.tile.blocks[scan.index] = material->material;
            scan.tile.block_names[scan.index] = material->name;
            ++scan.known;
        }
    }
    // A tile outside the loaded scene may have no cells yet. Give it a retry interval so it can't starve nearby work.
    auto [saved, first] = record.terrain.try_emplace(
        scan.tile.key, LiveTile{scan.tile, scan.tile.blocks, scan.tile.block_names, time});
    if (!first && scan.known != 0) {
        for (int i = 0; i < kTileCells; ++i)
            update_cell(saved->second, i, {scan.tile.blocks[i], scan.tile.block_names[i]}, time);
    }
    saved->second.sampled = time;
    scan.pending = false;
}

std::uint64_t runtime_id(std::uintptr_t actor) {
    std::uint64_t id = 0;
    (void)entity::read_bytes(entity::find_component(engine::sdk::Actor::from_address(actor), kRuntimeId, sizeof(id)), &id, sizeof(id));
    return id;
}

EquipmentItem equipment_item(std::uintptr_t stack) {
    actor::HeldItem held;
    EquipmentItem item;
    if (!stack || !actor::read_stack(stack, held, &item.name) || item.name.empty() || held.count <= 0)
        return {};
    item.aux = held.aux;
    item.count = static_cast<std::uint8_t>(held.count);
    item.damage = held.damage;
    for (const auto& [id, level] : actor::stack_enchants(stack))
        item.enchantments.push_back({static_cast<std::int16_t>(id), static_cast<std::int16_t>(level)});
    item.enchanted = !item.enchantments.empty();
    return item;
}

Actor pose(std::uintptr_t player, std::uint32_t identifier, std::uint32_t id, ActorKind kind,
           const actor::View& view, std::uint64_t runtime) {
    const auto width = static_cast<float>(std::max(view.high[0] - view.low[0], view.high[2] - view.low[2]));
    const auto height = view.high[1] - view.low[1];
    constexpr auto kLocalTint = 0xFFD8B16BU;
    std::int64_t unique = 0;
    (void)entity::read_bytes(entity::find_component(view.actor, kUniqueId, sizeof(unique)), &unique, sizeof(unique));
    Actor sample{id,
                 kind,
                 {static_cast<float>(view.x), static_cast<float>(view.y), static_cast<float>(view.z)},
                 std::clamp(width, 0.12F, 8.0F),
                 std::clamp(height, 0.12F, 8.0F),
                 std::remainder(view.yaw, 360.0F),
                 std::clamp(view.pitch, -90.0F, 90.0F),
                 std::clamp(std::hypot(view.motion[0], view.motion[2]) * 6.5F, 0.0F, 1.0F),
                 id == 0 ? kLocalTint : 0,
                 view.sneaking,
                 runtime,
                 unique,
                 engine::abi::read_string(view.actor.address() + layout::NameTag::ActorIdentifier, kMaxResourceName)};
    if (kind == ActorKind::item) {
        sample.main_hand = equipment_item(view.actor.address() + layout::ItemActor::Stack);
    } else {
        sample.main_hand = equipment_item(targeting::hand_stack(player, identifier, 0));
        sample.off_hand = equipment_item(targeting::hand_stack(player, identifier, 1));
        for (std::size_t slot = 0; slot < sample.armor.size(); ++slot)
            sample.armor[slot] = equipment_item(targeting::armor_stack(player, identifier, static_cast<int>(slot)));
    }
    return sample;
}

void nearby(std::uintptr_t player, Frame& frame, Vec3 origin) {
    const auto player_ref = engine::sdk::Actor::from_address(player);
    using namespace entity::component;
    std::array<entity::Found, 256> found{};
    const auto size = entity::each_with(player_ref, kActorOwner, kStateVector, kStateVectorSize, found);
    std::vector<std::pair<float, entity::Found>> nearest;
    nearest.reserve(size);
    for (std::size_t i = 0; i < size; ++i) {
        Vec3 position;
        if (entity::read_floats(found[i].component, &position.x, 3) && position.is_finite()) {
            const float distance = origin.distance_squared(position);
            if (distance < 48 * 48)
                nearest.emplace_back(distance, found[i]);
        }
    }
    const auto limit = std::min(nearest.size(), kMaxActors + 4);
    std::partial_sort(nearest.begin(), nearest.begin() + limit, nearest.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });
    for (std::size_t index = 0; index < limit && frame.actors.size() < kMaxActors; ++index) {
        const auto id = nearest[index].second.identifier;
        const auto remote = actor::actor_of(player_ref, id);
        actor::View view;
        if (!remote || remote.address() == player || !actor::read_view(remote, view))
            continue;
        const auto runtime = runtime_id(remote.address());
        if (runtime && engine::sdk::network::is_fake_player(runtime))
            continue;
        const auto kind = entity::has_component(remote, kItem) ? ActorKind::item
            : entity::has_component(remote, kPlayer)           ? ActorKind::player
                                                               : ActorKind::creature;
        frame.actors.push_back(pose(player, id, id + 1, kind, view, runtime));
    }
}

void discard_footage() {
    record.footage_bytes -= record.footage.front().game.size() + record.footage.front().with_modules.size();
    record.footage.pop_front();
}

void expire(Time time) {
    const Time length = length_ms.load(std::memory_order_relaxed);
    const Time low = time > length ? time - length : 0;
    while (record.frames.size() > 2 && (record.frames.front().time < low || record.frames.size() >= kMaxFrames))
        record.frames.pop_front();
    while (!record.changes.empty() && record.changes.front().time < record.frames.front().time) {
        apply_old_change(record.changes.front());
        record.changes.pop_front();
    }
    while (!record.markers.empty() && record.markers.front().time < record.frames.front().time)
        record.markers.pop_front();
    while (!record.sounds.empty() && record.sounds.front().time < record.frames.front().time)
        record.sounds.pop_front();
    while (!record.particles.empty() && record.particles.front().time < record.frames.front().time)
        record.particles.pop_front();
    while (!record.actor_events.empty() && record.actor_events.front().time < record.frames.front().time)
        record.actor_events.pop_front();
    while (!record.animations.empty() && record.animations.front().time < record.frames.front().time)
        record.animations.pop_front();
    while (!record.footage.empty() && record.footage.front().time < record.frames.front().time)
        discard_footage();
    if (time - record.last_expiry >= 1500) {
        record.last_expiry = time;
        const Time earliest = record.frames.front().time;
        std::erase_if(record.terrain, [earliest](const auto& pair) {
            return pair.second.sampled < earliest;
        });
    }
}

Time sample_clock(Clock::time_point now) {
    std::lock_guard footage_lock(footage_clock_mutex);
    if (footage_clock.session != record.session)
        footage_clock = {.session = record.session, .updated = now};
    footage_clock.client = actor::local_client().address();
    footage_clock.renderer = level_renderer(footage_clock.client);
    alive.store(true, std::memory_order_relaxed);
    return footage_clock.advance(now);
}

void on_turn(engine::sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = engine::sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    if (!enabled.load(std::memory_order_relaxed))
        return;
    if (!player || studio_visible()) {
        pause_clock();
        return;
    }

    std::lock_guard lock(mutex);
    const auto now = Clock::now();
    if (!enabled.load(std::memory_order_relaxed) || now - record.sampled < kSampleInterval)
        return;
    actor::View view;
    const auto region = world::player_region(local_player_ref);
    const auto registry = entity::registry_of(player_actor);
    if (!region || !registry || !actor::read_view(player_actor, view) || std::abs(view.x) >= 32000000 ||
        std::abs(view.z) >= 32000000 || std::abs(view.y) >= 8190 || !std::isfinite(view.x) || !std::isfinite(view.y) ||
        !std::isfinite(view.z)) {
        pause_clock();
        return;
    }
    if (record.region != region || record.registry != registry ||
        (!record.frames.empty() && record.frames.back().time >= 24U * 60 * 60 * 1000)) {
        record = {};
        record.session = ++next_session;
        record.region = region;
        record.registry = registry;
        record.grounded = view.on_ground;
    }
    const Time time = sample_clock(now);
    record.sampled = now;
    if (!record.frames.empty() && time <= record.frames.back().time)
        return;
    Frame frame;
    frame.time = time;
    std::uint32_t local_identifier = entity::kNoEntity;
    (void)entity::read_bytes(player + entity::component::kContextIdentifier, &local_identifier,
                             sizeof(local_identifier));
    Actor local = pose(player, local_identifier, 0, ActorKind::player, view, runtime_id(player));
    const float fov = std::clamp(engine::sdk::options::field_of_view(), 20.0F, 125.0F);
    frame.pov = {local.feet + Vec3{0, local.crouching ? 1.27F : 1.62F, 0}, local.pitch, local.yaw, fov};
    const auto feet = local.feet;
    frame.actors.push_back(std::move(local));
    nearby(player, frame, feet);
    record.frames.push_back(std::move(frame));
    expire(time);
    if (wants_marker.exchange(false, std::memory_order_relaxed))
        mark(time, MarkerKind::manual, "Moment");
    if (record.grounded && !view.on_ground && view.motion[1] > 0.12F)
        mark(time, MarkerKind::jump, "Jump");
    record.grounded = view.on_ground;
    const world::BlockReader reader(local_player_ref);
    inspect_hit(player, reader, time);
    record_terrain(reader, tile_of(block_of(feet)), time, now + kTerrainBudget);
}

void on_attack(std::uintptr_t, std::uintptr_t target) {
    if (!target || !enabled.load(std::memory_order_relaxed) || !alive.load(std::memory_order_relaxed))
        return;
    std::lock_guard lock(mutex);
    if (!record.frames.empty()) {
        const auto time = record.frames.back().time;
        if (record.markers.empty() || record.markers.back().kind != MarkerKind::attack ||
            time - record.markers.back().time >= 400) {
            mark(time, MarkerKind::attack, "Attack");
        }
    }
}

void install() {
    engine::hook::impl::local_player::listen_turn(&on_turn);
    engine::hook::impl::game_mode::listen_attack(&on_attack);
}

const engine::hook::Registration registration{install};

}

void set_recording(bool value) {
    std::lock_guard lock(mutex);
    if (value && !enabled.load(std::memory_order_relaxed)) {
        record = {};
        wants_marker.store(false, std::memory_order_relaxed);
        std::lock_guard footage_lock(footage_clock_mutex);
        footage_clock = {};
    }
    enabled.store(value, std::memory_order_relaxed);
    if (!value)
        alive.store(false, std::memory_order_relaxed);
}

void set_record_length(Time length) {
    length_ms.store(std::clamp<Time>(length, 15000, kMaxDuration), std::memory_order_relaxed);
}

RecordStatus recording_status() {
    std::lock_guard lock(mutex);
    std::lock_guard footage_lock(footage_clock_mutex);
    const Time length = record.frames.empty() ? 0 : record.frames.back().time - record.frames.front().time;
    return {enabled.load(std::memory_order_relaxed),
            alive.load(std::memory_order_relaxed) && Clock::now() - footage_clock.updated < kWorldTimeout,
            length, record.terrain.size()};
}

std::optional<Clip> capture_recent() {
    std::lock_guard lock(mutex);
    if (record.frames.size() < 2)
        return std::nullopt;

    const Time start = record.frames.front().time;
    Clip clip;
    clip.created = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch())
            .count());
    clip.title = "Replay " + std::to_string(clip.created % 10000000);
    clip.frames.assign(record.frames.begin(), record.frames.end());
    for (auto& frame : clip.frames)
        frame.time -= start;
    clip.block_names = record.block_names;
    clip.tiles.reserve(record.terrain.size());
    for (const auto& [key, tile] : record.terrain)
        clip.tiles.push_back(tile.base);
    for (auto change : record.changes) {
        if (record.terrain.contains(change.tile)) {
            change.time -= start;
            clip.changes.push_back(change);
        }
    }
    clip.markers.assign(record.markers.begin(), record.markers.end());
    for (auto& marker : clip.markers)
        marker.time -= start;

    Time end = record.frames.back().time;
    const auto include_tail = [&](const auto& samples) {
        if (!samples.empty())
            end = std::max(end, std::min(samples.back().time, start + kMaxDuration));
    };
    include_tail(record.footage);
    include_tail(record.sounds);
    include_tail(record.particles);
    include_tail(record.actor_events);
    include_tail(record.animations);
    if (end > record.frames.back().time) {
        Frame tail = clip.frames.back();
        tail.time = end - start;
        clip.frames.push_back(std::move(tail));
    }

    const auto copy_timed = [&](const auto& samples, auto& destination) {
        const auto limit = std::ranges::upper_bound(samples, end, {}, [](const auto& sample) { return sample.time; });
        destination.assign(samples.begin(), limit);
        for (auto& sample : destination)
            sample.time -= start;
    };
    copy_timed(record.sounds, clip.sounds);
    copy_timed(record.particles, clip.particles);
    copy_timed(record.actor_events, clip.actor_events);
    copy_timed(record.animations, clip.animations);
    copy_timed(record.footage, clip.footage);
    clip.edit.out = clip.duration();
    if (clip.footage.size() >= 2) {
        clip.edit.in = clip.footage.front().time;
        clip.edit.out = clip.footage.back().time;
    }
    clip.edit.free_camera = clip.frames.front().pov;
    trim_capture_gaps(clip);
    return clip;
}

bool is_recording_effects() {
    return enabled.load(std::memory_order_relaxed) && alive.load(std::memory_order_relaxed) &&
        !studio_visible();
}

std::optional<CaptureStamp> footage_stamp() {
    if (!enabled.load(std::memory_order_relaxed))
        return std::nullopt;
    std::lock_guard lock(footage_clock_mutex);
    if (!footage_clock.renderer)
        return std::nullopt;
    // Inventory, chat, containers and the pause screen can stop turn callbacks while the world is still loaded.
    if (studio_visible() || level_renderer(footage_clock.client) != footage_clock.renderer) {
        footage_clock.paused = true;
        alive.store(false, std::memory_order_relaxed);
        return std::nullopt;
    }
    alive.store(true, std::memory_order_relaxed);
    return CaptureStamp{footage_clock.session, footage_clock.advance(Clock::now())};
}

void record_footage(CaptureStamp stamp, FootageFrame frame) {
    if (frame.game.empty() || frame.game.size() > kMaxFootageFrameBytes ||
        frame.with_modules.size() > kMaxFootageFrameBytes)
        return;

    std::lock_guard lock(mutex);
    if (stamp.session != record.session || record.frames.empty() || stamp.time < record.frames.front().time ||
        (!record.footage.empty() && stamp.time <= record.footage.back().time))
        return;
    frame.time = stamp.time;
    const auto bytes = frame.game.size() + frame.with_modules.size();
    while (!record.footage.empty() &&
           (record.footage_bytes + bytes > kMaxFootageBytes || record.footage.size() == kMaxFootageFrames)) {
        discard_footage();
    }
    record.footage_bytes += bytes;
    record.footage.push_back(std::move(frame));
    if (stamp.time > record.frames.back().time + 2 * kSampleInterval.count()) {
        // Keep a world snapshot at the head of the rolling buffer during a long UI visit.
        Frame held = record.frames.back();
        held.time = stamp.time;
        record.frames.push_back(std::move(held));
        expire(stamp.time);
    }
}

namespace {

template <typename Event>
void record_event(Event event, std::deque<Event>& events, std::size_t limit) {
    std::lock_guard lock(mutex);
    if (!is_recording_effects() || record.frames.empty())
        return;
    {
        std::lock_guard footage_lock(footage_clock_mutex);
        const auto now = Clock::now();
        if (footage_clock.paused || now - footage_clock.updated >= kWorldTimeout)
            return;
        event.time = footage_clock.advance(now);
    }
    if (events.size() == limit)
        events.pop_front();
    events.push_back(std::move(event));
}

}

void record_sound(SoundEvent event) {
    record_event(std::move(event), record.sounds, kMaxSoundEvents);
}

void record_particle(ParticleEvent event) {
    record_event(std::move(event), record.particles, kMaxParticleEvents);
}

void record_actor_event(ActorEvent event) {
    record_event(event, record.actor_events, kMaxActorEvents);
}

void record_animation(AnimationEvent event) {
    record_event(std::move(event), record.animations, kMaxAnimationEvents);
}

void mark_moment() {
    wants_marker.store(true, std::memory_order_relaxed);
}

}
