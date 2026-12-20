#include "modules/hud/replay/BedrockWorld.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <random>
#include <sstream>
#include <string_view>

namespace bigtittes::replay {
namespace {

#include "BedrockPlayback.inc"

constexpr std::string_view kPack = "behavior_packs/bigtittes-replay/";
constexpr std::array<std::string_view, static_cast<std::size_t>(Material::count)> kFallbackBlocks{
    "minecraft:air", "minecraft:grass_block", "minecraft:dirt", "minecraft:stone", "minecraft:sand",
    "minecraft:water", "minecraft:oak_leaves", "minecraft:oak_log", "minecraft:glass", "minecraft:snow",
    "minecraft:ice", "minecraft:lava", "minecraft:brick_block", "minecraft:blackstone",
    "minecraft:pink_wool", "minecraft:iron_block", "minecraft:wheat", "minecraft:iron_ore",
    "minecraft:white_wool", "minecraft:deepslate", "minecraft:stone",
};

template <typename UInt>
void little(std::ostream& out, UInt value) {
    for (std::size_t byte = 0; byte < sizeof(value); ++byte)
        out.put(static_cast<char>((value >> (byte * 8)) & 0xFF));
}

constexpr auto make_crc_table() {
    std::array<std::uint32_t, 256> table{};
    for (std::uint32_t i = 0; i < table.size(); ++i) {
        auto value = i;
        for (int bit = 0; bit < 8; ++bit)
            value = (value >> 1) ^ ((value & 1) ? 0xEDB88320U : 0U);
        table[i] = value;
    }
    return table;
}

std::uint32_t checksum(std::string_view value) {
    constexpr auto table = make_crc_table();
    auto crc = 0xFFFFFFFFU;
    for (const unsigned char byte : value)
        crc = (crc >> 8) ^ table[(crc ^ byte) & 0xFF];
    return ~crc;
}

class WorldArchive {
public:
    explicit WorldArchive(const std::filesystem::path& path) : file_(path, std::ios::binary | std::ios::trunc) {
    }

    bool add(std::string name, std::string_view content) {
        const auto offset = file_.tellp();
        if (offset < 0 || content.size() > kLimit || static_cast<std::uintmax_t>(offset) + content.size() > kLimit)
            return false;
        const auto size = static_cast<std::uint32_t>(content.size());
        const auto crc = checksum(content);
        entries_.push_back({std::move(name), crc, size, static_cast<std::uint32_t>(offset)});
        const auto& entry = entries_.back();
        little(file_, 0x04034B50U);
        write_entry(entry);
        file_ << entry.name;
        if (!content.empty())
            file_.write(content.data(), static_cast<std::streamsize>(content.size()));
        return static_cast<bool>(file_);
    }

    bool finish() {
        const auto start = file_.tellp();
        for (const auto& entry : entries_) {
            little(file_, 0x02014B50U);
            little(file_, std::uint16_t{20});
            write_entry(entry);
            little(file_, std::uint16_t{0}); // comment length
            little(file_, std::uint16_t{0}); // disk
            little(file_, std::uint16_t{0}); // internal attributes
            little(file_, std::uint32_t{0}); // external attributes
            little(file_, entry.offset);
            file_ << entry.name;
        }
        const auto end = file_.tellp();
        if (start < 0 || end < start)
            return false;
        little(file_, 0x06054B50U);
        little(file_, std::uint32_t{0}); // single disk
        const auto count = static_cast<std::uint16_t>(entries_.size());
        little(file_, count);
        little(file_, count);
        little(file_, static_cast<std::uint32_t>(end - start));
        little(file_, static_cast<std::uint32_t>(start));
        little(file_, std::uint16_t{0});
        file_.close();
        return static_cast<bool>(file_);
    }

private:
    struct Entry {
        std::string name;
        std::uint32_t crc;
        std::uint32_t size;
        std::uint32_t offset;
    };
    static constexpr std::uintmax_t kLimit = 128 * 1024 * 1024;

    void write_entry(const Entry& entry) {
        little(file_, std::uint16_t{20});     // ZIP version
        little(file_, std::uint16_t{0x800});  // UTF-8 paths, stored entry
        little(file_, std::uint16_t{0});
        little(file_, std::uint16_t{0});
        little(file_, std::uint16_t{0x21});  // 1980-01-01
        little(file_, entry.crc);
        little(file_, entry.size);
        little(file_, entry.size);
        little(file_, static_cast<std::uint16_t>(entry.name.size()));
        little(file_, std::uint16_t{0});
    }

    std::ofstream file_;
    std::vector<Entry> entries_;
};

void json(std::ostream& out, std::string_view value) {
    constexpr std::string_view hex = "0123456789abcdef";
    out.put('"');
    for (const unsigned char ch : value) {
        if (ch == '"' || ch == '\\')
            out.put('\\').put(static_cast<char>(ch));
        else if (ch < 32)
            out << "\\u00" << hex[ch >> 4] << hex[ch & 0xF];
        else
            out.put(static_cast<char>(ch));
    }
    out.put('"');
}

template <typename Range, typename Write>
void array(std::ostream& out, const Range& range, Write write) {
    out.put('[');
    bool first = true;
    for (const auto& value : range) {
        if (!first)
            out.put(',');
        first = false;
        write(value);
    }
    out.put(']');
}

void vector(std::ostream& out, Vec3 point) {
    out << '[' << point.x << ',' << point.y << ',' << point.z << ']';
}

void equipment(std::ostream& out, const EquipmentItem& item) {
    if (!item.count) {
        out << "null";
        return;
    }
    out.put('[');
    json(out, item.name);
    out << ',' << static_cast<int>(item.count) << ',' << item.aux << ',' << item.enchanted << ',' << item.damage << ',';
    array(out, item.enchantments, [&](const EquipmentEnchantment& enchantment) {
        out << '[' << enchantment.id << ',' << enchantment.level << ']';
    });
    out.put(']');
}

void camera(std::ostream& out, const Camera& view, Vec3 origin) {
    out.put('[');
    vector(out, view.position - origin);
    out << ',' << view.pitch << ',' << view.yaw << ',' << view.fov << ']';
}

std::string session_data(const Clip& clip, Cell base) {
    const Vec3 origin{static_cast<float>(base.x * kTileSize), 0, static_cast<float>(base.z * kTileSize)};
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<float>::max_digits10);
    out << "export default {title:";
    json(out, clip.title);
    out << ",range:[" << clip.edit.in << ',' << clip.edit.out << "],speed:" << clip.edit.speed << ",hideActors:"
        << clip.edit.hide_actors << ",hideLocal:" << (clip.edit.mode == CameraMode::pov) << ",blocks:[";
    for (const auto name : kFallbackBlocks) {
        json(out, name);
        out.put(',');
    }
    for (const auto& name : clip.block_names) {
        json(out, name);
        out.put(',');
    }
    out << "],tiles:";
    const auto palette = [](Material material, std::uint16_t name) {
        return name ? kFallbackBlocks.size() + name - 1 : static_cast<std::size_t>(material);
    };
    array(out, clip.tiles, [&](const Tile& tile) {
        out << '[' << (tile.key.x - base.x) * kTileSize << ',' << tile.key.y * kTileSize << ','
            << (tile.key.z - base.z) * kTileSize << ",[";
        for (int index = 0; index < kTileCells;) {
            const auto id = palette(tile.blocks[index], tile.block_names[index]);
            const auto start = index++;
            while (index < kTileCells && palette(tile.blocks[index], tile.block_names[index]) == id)
                ++index;
            if (start)
                out.put(',');
            out << id << ',' << index - start;
        }
        out << "]]";
    });
    out << ",changes:";
    array(out, clip.changes, [&](const Change& change) {
        const auto cell = cell_at(change.tile, change.cell);
        out << '[' << change.time << ',' << cell.x - base.x * kTileSize << ',' << cell.y << ','
            << cell.z - base.z * kTileSize << ',' << palette(change.material, change.block_name) << ']';
    });
    out << ",frames:";
    array(out, clip.frames, [&](const Frame& frame) {
        out << '[' << frame.time << ',';
        camera(out, frame.pov, origin);
        out.put(',');
        camera(out, camera_at(clip.edit, frame, frame.time), origin);
        out.put(',');
        array(out, frame.actors, [&](const Actor& actor) {
            out << '[' << actor.id << ',' << static_cast<int>(actor.kind) << ',';
            out << '"' << actor.runtime_id << "\",\"" << actor.unique_id << "\",";
            json(out, actor.type);
            out.put(',');
            vector(out, actor.feet - origin);
            out << ',' << actor.pitch << ',' << actor.yaw << ',' << actor.gait << ',' << actor.crouching << ",[";
            equipment(out, actor.main_hand);
            out.put(',');
            equipment(out, actor.off_hand);
            for (const auto& piece : actor.armor) {
                out.put(',');
                equipment(out, piece);
            }
            out << "]]";
        });
        out.put(']');
    });
    out << ",sounds:";
    array(out, clip.sounds, [&](const SoundEvent& event) {
        out << '[' << event.time << ',' << static_cast<int>(event.action) << ',';
        json(out, event.name);
        out.put(',');
        vector(out, Vec3{event.packet_position.x / 8.0F, event.packet_position.y / 8.0F,
                         event.packet_position.z / 8.0F} - origin);
        out << ',' << event.volume << ',' << event.pitch << ',' << event.stop_all << ',' << event.stop_music << ']';
    });
    out << ",particles:";
    array(out, clip.particles, [&](const ParticleEvent& event) {
        out << '[' << event.time << ',';
        json(out, event.name);
        out.put(',');
        vector(out, event.position - origin);
        out << ",\"" << event.actor_unique_id << "\"]";
    });
    out << ",actorEvents:";
    array(out, clip.actor_events, [&](const ActorEvent& event) {
        out << '[' << event.time << ",\"" << event.runtime_id << "\"," << static_cast<int>(event.event) << ','
            << event.data << ']';
    });
    out << ",animations:";
    array(out, clip.animations, [&](const AnimationEvent& event) {
        out << '[' << event.time << ',';
        array(out, event.runtime_ids, [&](std::uint64_t id) { out << '"' << id << '"'; });
        out.put(',');
        json(out, event.animation);
        out.put(',');
        json(out, event.next_state);
        out.put(',');
        json(out, event.stop_expression);
        out.put(',');
        json(out, event.controller);
        out << ',' << event.blend_out << ']';
    });
    out << "};\n";
    return out.str();
}

void nbt_string(std::ostream& out, std::string_view value) {
    little(out, static_cast<std::uint16_t>(value.size()));
    out.write(value.data(), static_cast<std::streamsize>(value.size()));
}

std::string level_data(std::string_view title, int spawn_y) {
    std::ostringstream nbt;
    const auto named = [&](int type, std::string_view key) {
        nbt.put(static_cast<char>(type));
        nbt_string(nbt, key);
    };
    const auto integer = [&](std::string_view key, std::int32_t value) {
        named(3, key);
        little(nbt, static_cast<std::uint32_t>(value));
    };
    const auto flag = [&](std::string_view key, bool value) {
        named(1, key);
        nbt.put(value ? 1 : 0);
    };
    named(10, "");
    named(8, "LevelName");
    nbt_string(nbt, title);
    named(8, "FlatWorldLayers");
    nbt_string(nbt, R"({"biome_id":1,"block_layers":[{"block_name":"minecraft:air","count":1}],"encoding_version":6,"structure_options":null,"world_version":"version.post_1_18"})");
    named(4, "RandomSeed");
    little(nbt, std::uint64_t{0});
    integer("StorageVersion", 10);
    integer("Generator", 2);
    integer("GameType", 1);
    integer("Difficulty", 0);
    integer("SpawnX", 0);
    integer("SpawnY", spawn_y);
    integer("SpawnZ", 0);
    flag("commandsEnabled", true);
    flag("hasBeenLoadedInCreative", true);
    flag("doMobSpawning", false);
    flag("doDaylightCycle", false);
    named(10, "experiments");
    flag("gametest", true);
    flag("experiments_ever_used", true);
    flag("saved_with_toggled_experiments", true);
    nbt.put(0);
    nbt.put(0);
    const auto data = nbt.str();
    std::ostringstream out;
    little(out, std::uint32_t{10});
    little(out, static_cast<std::uint32_t>(data.size()));
    out << data;
    return out.str();
}

std::string uuid(std::mt19937& random) {
    std::array<std::uint8_t, 16> bytes{};
    for (auto& byte : bytes)
        byte = static_cast<std::uint8_t>(random());
    bytes[6] = (bytes[6] & 15) | 0x40;
    bytes[8] = (bytes[8] & 63) | 0x80;
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10)
            out.put('-');
        out << std::setw(2) << static_cast<unsigned>(bytes[i]);
    }
    return out.str();
}

std::string manifest(const std::string& pack_uuid, std::mt19937& random) {
    return R"({"format_version":2,"header":{"name":"BigTittes Replay","description":"Plays this clip inside an independent Bedrock world.","uuid":")" +
        pack_uuid + R"(","version":[1,0,0],"min_engine_version":[1,26,70]},"modules":[{"type":"data","uuid":")" +
        uuid(random) + R"(","version":[1,0,0]},{"type":"script","language":"javascript","entry":"scripts/main.js","uuid":")" +
        uuid(random) + R"(","version":[1,0,0]}],"dependencies":[{"module_name":"@minecraft/server","version":"2.12.0"},{"module_name":"@minecraft/server-ui","version":"2.0.0"},{"module_name":"@minecraft/server-gametest","version":"1.0.0-beta"}]})";
}

}

bool save_bedrock_world(const std::filesystem::path& path, const Clip& clip, std::string& error) {
    error.clear();
    if (clip.frames.size() < 2 || clip.edit.in >= clip.edit.out || clip.edit.out > clip.duration()) {
        error = "The replay has no playable range.";
        return false;
    }

    const Vec3 eye = clip.frames.front().pov.position;
    const auto base = tile_of({static_cast<int>(std::floor(eye.x)), 0, static_cast<int>(std::floor(eye.z))});
    auto temporary = path;
    temporary += ".writing";
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    try {
        std::mt19937 random{std::random_device{}()};
        const auto pack_uuid = uuid(random);
        const auto packs = R"([{"pack_id":")" + pack_uuid + R"(","version":[1,0,0]}])";
        const auto title = clip.title + " (BigTittes Replay)";
        // Empty LevelDB manifest with the bytewise comparator. Bedrock generates the flat chunks on demand.
        constexpr char empty_manifest[] =
            "\x56\xf9\xb8\xf8\x1c\x00\x01\x01\x1a" "leveldb.BytewiseComparator"
            "\xa4\x9c\x8b\xbe\x08\x00\x01\x02\x03\x09\x00\x03\x04\x04\x00";
        WorldArchive archive(temporary);
        if (archive.add("level.dat", level_data(title, static_cast<int>(std::clamp(eye.y, -60.0F, 316.0F)))) &&
            archive.add("levelname.txt", title) &&
            archive.add("db/CURRENT", "MANIFEST-000002\n") &&
            archive.add("db/MANIFEST-000002", {empty_manifest, sizeof(empty_manifest) - 1}) &&
            archive.add("db/000003.log", {}) &&
            archive.add("world_behavior_packs.json", packs) &&
            archive.add(std::string(kPack) + "manifest.json", manifest(pack_uuid, random)) &&
            archive.add(std::string(kPack) + "scripts/main.js", kBedrockPlayback) &&
            archive.add(std::string(kPack) + "scripts/clip.js", session_data(clip, base)) &&
            archive.finish()) {
            std::filesystem::rename(temporary, path, ec);
            if (!ec)
                return true;
            error = ec.message();
        } else {
            error = "Could not write the Bedrock world.";
        }
    } catch (const std::exception& exception) {
        error = exception.what();
    }
    std::filesystem::remove(temporary, ec);
    return false;
}

}
