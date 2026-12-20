#include "modules/hud/replay/Clip.hpp"

#include <algorithm>
#include <bit>
#include <fstream>
#include <limits>
#include <unordered_set>

namespace bigtittes::replay {
namespace {

constexpr std::array<char, 6> kMagic{'C', 'O', 'R', 'R', 'P', 'L'};
constexpr std::uint16_t kVersion = 5;
constexpr std::uintmax_t kMaxFile = 64 * 1024 * 1024 + kMaxFootageBytes;
static_assert(std::endian::native == std::endian::little && sizeof(int) == 4 && sizeof(float) == 4);

struct Writer {
    std::ostream& stream;

    void bytes(const void* data, std::size_t n) {
        if (n != 0)
            stream.write(static_cast<const char*>(data), static_cast<std::streamsize>(n));
    }
    template <class T>
    void scalar(const T& value) {
        bytes(&value, sizeof(value));
    }
    void string(const std::string& value, std::uint32_t limit) {
        const auto n = static_cast<std::uint32_t>(value.size());
        if (value.size() > limit) {
            stream.setstate(std::ios::failbit);
            return;
        }
        scalar(n);
        bytes(value.data(), n);
    }
    void jpeg(const std::vector<std::uint8_t>& value) {
        if (value.size() > kMaxFootageFrameBytes) {
            stream.setstate(std::ios::failbit);
            return;
        }
        scalar(static_cast<std::uint32_t>(value.size()));
        bytes(value.data(), value.size());
    }
    template <class T, class Function>
    void vector(const std::vector<T>& values, std::uint32_t limit, Function field) {
        if (values.size() > limit) {
            stream.setstate(std::ios::failbit);
            return;
        }
        scalar(static_cast<std::uint32_t>(values.size()));
        for (const auto& value : values)
            field(*this, value);
    }
};

struct Reader {
    std::istream& stream;

    void bytes(void* data, std::size_t n) {
        if (n != 0)
            stream.read(static_cast<char*>(data), static_cast<std::streamsize>(n));
    }
    template <class T>
    void scalar(T& value) {
        bytes(&value, sizeof(value));
    }
    void scalar(bool& value) {
        std::uint8_t raw = 0;
        scalar(raw);
        if (raw > 1)
            stream.setstate(std::ios::failbit);
        value = raw != 0;
    }
    [[nodiscard]] std::uint32_t count(std::uint32_t limit) {
        std::uint32_t value = 0;
        scalar(value);
        if (value > limit)
            stream.setstate(std::ios::failbit);
        return stream ? value : 0;
    }
    void string(std::string& value, std::uint32_t limit) {
        value.resize(count(limit));
        bytes(value.data(), value.size());
    }
    void jpeg(std::vector<std::uint8_t>& value) {
        value.resize(count(kMaxFootageFrameBytes));
        bytes(value.data(), value.size());
    }
    template <class T, class Function>
    void vector(std::vector<T>& values, std::uint32_t limit, Function field) {
        const auto size = count(limit);
        values.reserve(size);
        for (std::uint32_t i = 0; i < size && stream; ++i)
            field(*this, values.emplace_back());
    }
};

void position(auto& io, auto& value) {
    io.scalar(value.x);
    io.scalar(value.y);
    io.scalar(value.z);
}

void camera(auto& io, auto& value) {
    position(io, value.position);
    io.scalar(value.pitch);
    io.scalar(value.yaw);
    io.scalar(value.fov);
}

void tile(auto& io, auto& value, std::uint16_t version) {
    position(io, value.key);
    io.bytes(value.blocks.data(), value.blocks.size());
    if (version >= 3)
        io.bytes(value.block_names.data(), value.block_names.size() * sizeof(std::uint16_t));
}

void change(auto& io, auto& value, std::uint16_t version) {
    io.scalar(value.time);
    position(io, value.tile);
    io.scalar(value.cell);
    io.scalar(value.material);
    if (version >= 3)
        io.scalar(value.block_name);
}

void equipment(auto& io, auto& value, std::uint16_t version) {
    io.scalar(value.count);
    if (value.count != 0) {
        io.string(value.name, kMaxResourceName);
        io.scalar(value.aux);
        io.scalar(value.enchanted);
        if (version >= 4) {
            io.scalar(value.damage);
            io.vector(value.enchantments, kMaxItemEnchantments, [](auto& a, auto& v) {
                a.scalar(v.id);
                a.scalar(v.level);
            });
        }
    }
}

void actor(auto& io, auto& value, std::uint16_t version) {
    io.scalar(value.id);
    io.scalar(value.kind);
    position(io, value.feet);
    io.scalar(value.width);
    io.scalar(value.height);
    io.scalar(value.yaw);
    io.scalar(value.pitch);
    io.scalar(value.gait);
    io.scalar(value.tint);
    io.scalar(value.crouching);
    if (version >= 2) {
        io.scalar(value.runtime_id);
        io.scalar(value.unique_id);
        io.string(value.type, kMaxResourceName);
        equipment(io, value.main_hand, version);
        equipment(io, value.off_hand, version);
        for (auto& piece : value.armor)
            equipment(io, piece, version);
    }
}

void frame(auto& io, auto& value, std::uint16_t version) {
    io.scalar(value.time);
    camera(io, value.pov);
    io.vector(value.actors, kMaxActors, [version](auto& a, auto& v) {
        actor(a, v, version);
    });
}

void marker(auto& io, auto& value) {
    io.scalar(value.time);
    io.scalar(value.kind);
    io.string(value.label, 80);
}

void edit(auto& io, auto& value, std::uint16_t version) {
    io.scalar(value.in);
    io.scalar(value.out);
    io.scalar(value.speed);
    io.scalar(value.mode);
    io.scalar(value.subject);
    camera(io, value.free_camera);
    io.scalar(value.hide_actors);
    io.vector(value.keys, kMaxKeys, [](auto& a, auto& v) {
        a.scalar(v.time);
        camera(a, v.camera);
        a.scalar(v.ease);
    });
    if (version >= 5)
        io.scalar(value.hide_modules);
}

void sound(auto& io, auto& value) {
    io.scalar(value.time);
    io.scalar(value.action);
    io.string(value.name, kMaxResourceName);
    position(io, value.packet_position);
    io.scalar(value.volume);
    io.scalar(value.pitch);
    io.scalar(value.loop_count);
    io.scalar(value.stop_all);
    io.scalar(value.stop_music);
}

void particle(auto& io, auto& value) {
    io.scalar(value.time);
    io.string(value.name, kMaxResourceName);
    position(io, value.position);
    io.scalar(value.actor_unique_id);
    io.scalar(value.dimension);
}

void actor_event(auto& io, auto& value) {
    io.scalar(value.time);
    io.scalar(value.runtime_id);
    io.scalar(value.event);
    io.scalar(value.data);
}

void animation(auto& io, auto& value) {
    io.scalar(value.time);
    io.vector(value.runtime_ids, kMaxAnimationTargets, [](auto& a, auto& v) { a.scalar(v); });
    io.string(value.animation, kMaxResourceName);
    io.string(value.next_state, kMaxResourceName);
    io.string(value.stop_expression, kMaxAnimationExpression);
    io.string(value.controller, kMaxResourceName);
    io.scalar(value.blend_out);
}

void body(auto& io, auto& clip, std::uint16_t version) {
    io.vector(clip.tiles, kMaxTiles, [version](auto& a, auto& v) {
        tile(a, v, version);
    });
    io.vector(clip.changes, kMaxChanges, [version](auto& a, auto& v) {
        change(a, v, version);
    });
    io.vector(clip.frames, kMaxFrames, [version](auto& a, auto& v) {
        frame(a, v, version);
    });
    io.vector(clip.markers, kMaxMarkers, [](auto& a, auto& v) {
        marker(a, v);
    });
    if (version >= 3) {
        io.vector(clip.block_names, kMaxBlockNames, [](auto& a, auto& v) { a.string(v, kMaxResourceName); });
    }
    edit(io, clip.edit, version);
    if (version >= 2) {
        io.vector(clip.sounds, kMaxSoundEvents, [](auto& a, auto& v) { sound(a, v); });
        io.vector(clip.particles, kMaxParticleEvents, [](auto& a, auto& v) { particle(a, v); });
        io.vector(clip.actor_events, kMaxActorEvents, [](auto& a, auto& v) { actor_event(a, v); });
    }
    if (version >= 4) {
        io.vector(clip.animations, kMaxAnimationEvents, [](auto& a, auto& v) { animation(a, v); });
    }
    if (version >= 5) {
        io.vector(clip.footage, kMaxFootageFrames, [](auto& a, auto& v) {
            a.scalar(v.time);
            a.jpeg(v.game);
            a.jpeg(v.with_modules);
        });
    }
}

bool valid_position(Vec3 value) {
    return value.is_finite() && std::abs(value.x) <= 32000000 && std::abs(value.z) <= 32000000 &&
        std::abs(value.y) <= 8192;
}

bool valid_camera(const Camera& value) {
    return valid_position(value.position) && std::abs(value.pitch) <= 90 && std::abs(value.yaw) <= 100000 &&
        value.fov >= 20 && value.fov <= 125;
}

bool valid_tile(Cell key) {
    return std::abs(static_cast<std::int64_t>(key.x)) <= 4000001 &&
        std::abs(static_cast<std::int64_t>(key.z)) <= 4000001 && key.y >= -1024 && key.y <= 1024;
}

bool valid(const Clip& clip) {
    const auto duration = clip.duration();
    if (clip.title.empty() || clip.frames.size() < 2 || clip.frames.front().time != 0 || duration == 0 ||
        duration > kMaxDuration || clip.edit.in >= clip.edit.out || clip.edit.out > duration ||
        !(clip.edit.speed >= 0.125F && clip.edit.speed <= 4.0F) || clip.edit.mode >= CameraMode::count ||
        !valid_camera(clip.edit.free_camera)) {
        return false;
    }
    if (std::ranges::any_of(clip.block_names, [](const auto& name) { return name.empty(); }))
        return false;
    std::unordered_set<Cell, CellHash> tiles;
    for (const auto& item : clip.tiles) {
        if (!valid_tile(item.key) || !tiles.insert(item.key).second ||
            !std::ranges::all_of(item.blocks, [](Material block) {
                return block < Material::count;
            }) || std::ranges::any_of(item.block_names, [&](auto id) { return id > clip.block_names.size(); })) {
            return false;
        }
    }
    Time last = 0;
    for (const auto& item : clip.changes) {
        if (item.time < last || item.time > duration || !tiles.contains(item.tile) || item.cell >= kTileCells ||
            item.material >= Material::count || item.block_name > clip.block_names.size()) {
            return false;
        }
        last = item.time;
    }
    bool first = true;
    for (const auto& item : clip.frames) {
        if ((!first && item.time <= last) || !valid_camera(item.pov))
            return false;
        first = false;
        last = item.time;
        for (const auto& posed : item.actors) {
            if (posed.kind >= ActorKind::count || !valid_position(posed.feet) ||
                !(posed.width > 0 && posed.width <= 8 && posed.height > 0 && posed.height <= 8) ||
                !(std::abs(posed.yaw) <= 100000 && std::abs(posed.pitch) <= 90 && std::abs(posed.gait) <= 20)) {
                return false;
            }
        }
    }
    first = true;
    for (const auto& key : clip.edit.keys) {
        if ((!first && key.time <= last) || key.time > duration || key.ease >= Ease::count || !valid_camera(key.camera))
            return false;
        first = false;
        last = key.time;
    }
    last = 0;
    for (const auto& entry : clip.markers) {
        if (entry.time < last || entry.time > duration || entry.kind >= MarkerKind::count)
            return false;
        last = entry.time;
    }
    last = 0;
    for (const auto& event : clip.sounds) {
        if (event.time < last || event.time > duration || event.action >= SoundAction::count ||
            !std::isfinite(event.volume) || !std::isfinite(event.pitch) ||
            (event.name.empty() && (event.action == SoundAction::play || (!event.stop_all && !event.stop_music)))) {
            return false;
        }
        last = event.time;
    }
    last = 0;
    for (const auto& event : clip.particles) {
        if (event.time < last || event.time > duration || event.name.empty() || !valid_position(event.position))
            return false;
        last = event.time;
    }
    last = 0;
    for (const auto& event : clip.actor_events) {
        if (event.time < last || event.time > duration || !event.runtime_id)
            return false;
        last = event.time;
    }
    last = 0;
    for (const auto& event : clip.animations) {
        if (event.time < last || event.time > duration || event.runtime_ids.empty() ||
            event.animation.empty() || !std::isfinite(event.blend_out)) {
            return false;
        }
        last = event.time;
    }
    first = true;
    std::size_t footage_bytes = 0;
    for (const auto& frame : clip.footage) {
        footage_bytes += frame.game.size() + frame.with_modules.size();
        if ((!first && frame.time <= last) || frame.time > duration || frame.game.empty() ||
            frame.game.size() > kMaxFootageFrameBytes || frame.with_modules.size() > kMaxFootageFrameBytes ||
            footage_bytes > kMaxFootageBytes) {
            return false;
        }
        first = false;
        last = frame.time;
    }
    return true;
}

bool head(Reader& reader, ClipInfo& info, std::uint16_t& version) {
    std::array<char, kMagic.size()> magic{};
    reader.bytes(magic.data(), magic.size());
    reader.scalar(version);
    if (magic != kMagic || version == 0 || version > kVersion)
        return false;
    reader.scalar(info.created);
    reader.scalar(info.duration);
    reader.string(info.title, 96);
    return reader.stream && info.duration <= kMaxDuration && !info.title.empty();
}

}

bool save_clip(const std::filesystem::path& path, const Clip& clip, std::string& error) {
    error.clear();
    if (!valid(clip)) {
        error = "Clip has incomplete or invalid data.";
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    auto temporary = path;
    temporary += ".writing";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    Writer writer{output};
    writer.bytes(kMagic.data(), kMagic.size());
    writer.scalar(kVersion);
    writer.scalar(clip.created);
    writer.scalar(clip.duration());
    writer.string(clip.title, 96);
    body(writer, clip, kVersion);
    const auto size = output.tellp();
    if (size >= 0 && static_cast<std::uintmax_t>(size) > kMaxFile) {
        output.close();
        std::filesystem::remove(temporary, ec);
        error = "The replay exceeds the file size limit.";
        return false;
    }
    output.close();
    if (output) {
        std::filesystem::rename(temporary, path, ec);
        if (!ec)
            return true;
    }
    error = ec ? "Could not replace the clip. " + ec.message() : "Could not write the clip.";
    std::filesystem::remove(temporary, ec);
    return false;
}

bool load_clip(const std::filesystem::path& path, Clip& clip, std::string& error) {
    error.clear();
    std::error_code ec;
    if (std::filesystem::file_size(path, ec) > kMaxFile || ec) {
        error = "The clip is missing or too large.";
        return false;
    }
    std::ifstream input(path, std::ios::binary);
    Reader reader{input};
    ClipInfo info;
    Clip loaded;
    std::uint16_t version = 0;
    if (!head(reader, info, version)) {
        error = "This file is not a supported replay.";
        return false;
    }
    loaded.title = std::move(info.title);
    loaded.created = info.created;
    body(reader, loaded, version);
    if (!input || input.peek() != std::char_traits<char>::eof() || loaded.duration() != info.duration ||
        !valid(loaded)) {
        error = "The replay is incomplete or damaged.";
        return false;
    }
    clip = std::move(loaded);
    return true;
}

std::vector<ClipInfo> list_clips(const std::filesystem::path& folder, std::string& error) {
    error.clear();
    std::vector<ClipInfo> result;
    std::error_code ec;
    if (!std::filesystem::exists(folder, ec))
        return result;
    for (std::filesystem::directory_iterator item(folder, ec), end; item != end && !ec; item.increment(ec)) {
        if (!item->is_regular_file(ec) || item->path().extension() != ".crpl")
            continue;
        std::ifstream input(item->path(), std::ios::binary);
        Reader reader{input};
        ClipInfo info;
        std::uint16_t version = 0;
        if (head(reader, info, version)) {
            info.path = item->path();
            result.push_back(std::move(info));
        }
    }
    if (ec)
        error = "Could not read the replay library. " + ec.message();
    std::ranges::sort(result, std::greater{}, &ClipInfo::created);
    return result;
}

}
