#include "rendering/ui/GameIcons.hpp"

#include "platform/Paths.hpp"
#include "rendering/ui/Icons.hpp"

#include <stb_image.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <unordered_map>
#include <vector>

namespace bigtittes::rendering::ui::game_icons {
namespace {

namespace fs = std::filesystem;

constexpr std::size_t kHeader = 16;
constexpr std::size_t kEntry = 256;
constexpr std::size_t kNameLimit = 247;
constexpr std::size_t kOffsetField = 248;

struct Archive {
    std::vector<char> data;
    std::unordered_map<std::string, std::pair<std::uint32_t, std::uint32_t>> files;
    std::size_t base = 0;
};

using Textures = std::unordered_map<std::string, std::vector<std::string>>;

std::vector<fs::path> packs;
std::map<fs::path, std::unique_ptr<Archive>> archives;
Textures item_textures;
Textures terrain_textures;
std::unordered_map<std::string, std::string> block_textures;
std::set<std::string> failed;
bool loaded = false;

std::optional<std::vector<char>> read_file(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return std::nullopt;
    }
    return std::vector<char>(std::istreambuf_iterator<char>(file), {});
}

Archive* archive(const fs::path& path) {
    auto& slot = archives[path];
    if (slot) {
        return slot->data.empty() ? nullptr : slot.get();
    }
    slot = std::make_unique<Archive>();
    auto data = read_file(path);
    if (!data || data->size() < kHeader) {
        return nullptr;
    }
    std::uint32_t count = 0;
    std::memcpy(&count, data->data() + 8, sizeof(count));
    if (data->size() < kHeader + static_cast<std::size_t>(count) * kEntry) {
        return nullptr;
    }
    slot->base = kHeader + static_cast<std::size_t>(count) * kEntry;
    for (std::uint32_t index = 0; index < count; ++index) {
        const char* entry = data->data() + kHeader + static_cast<std::size_t>(index) * kEntry;
        const std::size_t length = std::min<std::size_t>(static_cast<unsigned char>(entry[0]), kNameLimit);
        std::uint32_t offset = 0;
        std::uint32_t size = 0;
        std::memcpy(&offset, entry + kOffsetField, sizeof(offset));
        std::memcpy(&size, entry + kOffsetField + 4, sizeof(size));
        slot->files.emplace(std::string(entry + 1, length), std::make_pair(offset, size));
    }
    slot->data = std::move(*data);
    return slot.get();
}

std::optional<std::vector<char>> pack_file(const fs::path& pack, std::string_view relative) {
    if (auto loose = read_file(pack / fs::path(relative))) {
        return loose;
    }
    const fs::path inside(relative);
    Archive* bundle = archive(pack / "__brarchive" / (inside.parent_path().string() + ".brarchive"));
    if (bundle == nullptr) {
        return std::nullopt;
    }
    const auto found = bundle->files.find(inside.filename().string());
    if (found == bundle->files.end() ||
        bundle->base + found->second.first + found->second.second > bundle->data.size()) {
        return std::nullopt;
    }
    const char* start = bundle->data.data() + bundle->base + found->second.first;
    return std::vector<char>(start, start + found->second.second);
}

class Json {
public:
    explicit Json(std::string_view text) : text_(text) {
    }

    void texture_data(Textures& out) {
        skip();
        if (!consume('{')) {
            return;
        }
        while (skip(), !done() && peek() != '}') {
            const std::string key = string();
            skip();
            consume(':');
            if (key == "texture_data") {
                entries(out);
            } else {
                value(nullptr);
            }
            skip();
            consume(',');
        }
    }

    void blocks(std::unordered_map<std::string, std::string>& out) {
        skip();
        if (!consume('{')) {
            return;
        }
        while (skip(), !done() && peek() != '}') {
            const std::string key = string();
            skip();
            consume(':');
            skip();
            std::string texture;
            if (consume('{')) {
                while (skip(), !done() && peek() != '}') {
                    const std::string field = string();
                    skip();
                    consume(':');
                    skip();
                    if (field == "textures") {
                        texture = faces();
                    } else {
                        value(nullptr);
                    }
                    skip();
                    consume(',');
                }
                consume('}');
            } else {
                value(nullptr);
            }
            if (!texture.empty()) {
                out[key] = std::move(texture);
            }
            skip();
            consume(',');
        }
    }

private:
    std::string faces() {
        if (!done() && peek() == '"') {
            return string();
        }
        if (!consume('{')) {
            value(nullptr);
            return {};
        }
        std::unordered_map<std::string, std::string> sides;
        std::string first;
        while (skip(), !done() && peek() != '}') {
            const std::string face = string();
            skip();
            consume(':');
            skip();
            std::vector<std::string> named;
            value(&named);
            if (!named.empty()) {
                if (first.empty()) {
                    first = named.front();
                }
                sides[face] = named.front();
            }
            skip();
            consume(',');
        }
        consume('}');
        for (const char* face : {"side", "north", "south", "up"}) {
            if (const auto found = sides.find(face); found != sides.end()) {
                return found->second;
            }
        }
        return first;
    }

    void entries(Textures& out) {
        skip();
        if (!consume('{')) {
            value(nullptr);
            return;
        }
        while (skip(), !done() && peek() != '}') {
            const std::string key = string();
            skip();
            consume(':');
            skip();
            std::vector<std::string> paths;
            if (consume('{')) {
                while (skip(), !done() && peek() != '}') {
                    const std::string field = string();
                    skip();
                    consume(':');
                    value(field == "textures" ? &paths : nullptr);
                    skip();
                    consume(',');
                }
                consume('}');
            } else {
                value(nullptr);
            }
            out[key] = std::move(paths);
            skip();
            consume(',');
        }
        consume('}');
    }

    void value(std::vector<std::string>* paths) {
        skip();
        if (done()) {
            return;
        }
        const char c = peek();
        if (c == '"') {
            std::string text = string();
            if (paths != nullptr) {
                paths->push_back(std::move(text));
            }
        } else if (c == '[') {
            ++at_;
            while (skip(), !done() && peek() != ']') {
                value(paths);
                skip();
                consume(',');
            }
            consume(']');
        } else if (c == '{') {
            ++at_;
            while (skip(), !done() && peek() != '}') {
                const std::string field = string();
                skip();
                consume(':');
                std::vector<std::string> inner;
                value(field == "path" ? &inner : nullptr);
                if (paths != nullptr && !inner.empty()) {
                    paths->push_back(inner.front());
                }
                skip();
                consume(',');
            }
            consume('}');
        } else {
            while (!done() && peek() != ',' && peek() != '}' && peek() != ']') {
                ++at_;
            }
        }
    }

    std::string string() {
        std::string out;
        if (!consume('"')) {
            ++at_;
            return out;
        }
        while (!done() && peek() != '"') {
            if (peek() == '\\' && at_ + 1 < text_.size()) {
                ++at_;
            }
            out.push_back(text_[at_++]);
        }
        consume('"');
        return out;
    }

    void skip() {
        while (!done()) {
            if (std::isspace(static_cast<unsigned char>(peek()))) {
                ++at_;
            } else if (text_.substr(at_, 2) == "//") {
                while (!done() && peek() != '\n') {
                    ++at_;
                }
            } else {
                break;
            }
        }
    }

    bool consume(char c) {
        if (!done() && peek() == c) {
            ++at_;
            return true;
        }
        return false;
    }

    [[nodiscard]] bool done() const {
        return at_ >= text_.size();
    }
    [[nodiscard]] char peek() const {
        return text_[at_];
    }

    std::string_view text_;
    std::size_t at_ = 0;
};

// the versioned packs layer on top of the base one, oldest first: newer blocks (oak_planks...) only exist there
std::vector<fs::path> layered() {
    std::vector<fs::path> order;
    if (!packs.empty()) {
        order.push_back(packs.front());
        order.insert(order.end(), packs.rbegin(), packs.rend() - 1);
    }
    return order;
}

void load_index(std::string_view file, Textures& out) {
    for (const auto& pack : layered()) {
        if (auto data = pack_file(pack, std::string("textures/") + std::string(file))) {
            Json(std::string_view(data->data(), data->size())).texture_data(out);
        }
    }
}

// "vanilla_1.21.110" after "vanilla_1.21.20": by the numbers, not the text
std::vector<int> version_of(const fs::path& pack) {
    std::vector<int> parts;
    const std::string name = pack.filename().string();
    int current = -1;
    for (const char c : name.substr(name.find('_') + 1)) {
        if (c >= '0' && c <= '9') {
            current = (current < 0 ? 0 : current * 10) + (c - '0');
        } else if (current >= 0) {
            parts.push_back(current);
            current = -1;
        }
    }
    if (current >= 0) {
        parts.push_back(current);
    }
    return parts;
}

void load() {
    loaded = true;
    const fs::path data = platform::paths::game_data();
    if (data.empty()) {
        return;
    }
    const fs::path root = data / "resource_packs";
    std::error_code error;
    packs.push_back(root / "vanilla");
    std::vector<fs::path> versions;
    for (const auto& entry : fs::directory_iterator(root, error)) {
        const std::string name = entry.path().filename().string();
        if (entry.is_directory(error) && name.starts_with("vanilla_1")) {
            versions.push_back(entry.path());
        }
    }
    std::sort(versions.begin(), versions.end(), [](const fs::path& a, const fs::path& b) {
        return version_of(a) > version_of(b);
    });
    packs.insert(packs.end(), versions.begin(), versions.end());
    load_index("item_texture.json", item_textures);
    load_index("terrain_texture.json", terrain_textures);
    for (const auto& pack : layered()) {
        if (auto data = read_file(pack / "blocks.json")) {
            Json(std::string_view(data->data(), data->size())).blocks(block_textures);
        }
    }
}

bool decode(const std::string& name, const std::string& path) {
    for (const auto& pack : packs) {
        for (const char* extension : {".png", ".tga"}) {
            const auto data = pack_file(pack, path + extension);
            if (!data) {
                continue;
            }
            int width = 0;
            int height = 0;
            int channels = 0;
            stbi_uc* pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(data->data()),
                                                    static_cast<int>(data->size()), &width, &height, &channels, 4);
            if (pixels == nullptr) {
                continue;
            }
            if (height > width) {
                height = width;
            }
            // item textures are 16 pixel art: blown up with linear filtering they smear, so they're blown up 4x by
            // nearest first and every mip below that stays sharp
            if (width <= 32) {
                constexpr int kFactor = 4;
                std::vector<stbi_uc> big(static_cast<std::size_t>(width * kFactor) * height * kFactor * 4);
                for (int y = 0; y < height * kFactor; ++y) {
                    for (int x = 0; x < width * kFactor; ++x) {
                        std::memcpy(&big[(static_cast<std::size_t>(y) * width * kFactor + x) * 4],
                                    &pixels[(static_cast<std::size_t>(y / kFactor) * width + x / kFactor) * 4], 4);
                    }
                }
                stbi_image_free(pixels);
                return icons::add(name, big.data(), width * kFactor, height * kFactor);
            }
            const bool added = icons::add(name, pixels, width, height);
            stbi_image_free(pixels);
            return added;
        }
    }
    return false;
}

std::string load_path(const std::string& path) {
    std::string name = "game:" + path;
    if (icons::has(name)) {
        return name;
    }
    if (failed.contains(name) || !decode(name, path)) {
        failed.insert(name);
        return {};
    }
    return name;
}

std::string from_table(const Textures& table, const std::string& key, int frame) {
    const auto found = table.find(key);
    if (found == table.end() || found->second.empty()) {
        return {};
    }
    return load_path(
        found->second[static_cast<std::size_t>(std::clamp(frame, 0, static_cast<int>(found->second.size()) - 1))]);
}

}

std::string resolve_block(std::string_view block, int aux) {
    if (!loaded) {
        load();
    }
    const auto lookup = [aux](const std::string& name) {
        const auto found = block_textures.find(name);
        return from_table(terrain_textures, found != block_textures.end() ? found->second : name, aux);
    };
    std::string icon = lookup(std::string(block));
    // the game renamed some blocks ("grass_block") that the resource pack still keys by the old name ("grass")
    if (icon.empty() && block.ends_with("_block")) {
        icon = lookup(std::string(block.substr(0, block.size() - 6)));
    }
    return icon;
}

std::string resolve(std::string_view atlas, std::string_view key, int frame) {
    if (key.empty()) {
        return {};
    }
    if (!loaded) {
        load();
    }
    return from_table(atlas == "atlas.terrain" ? terrain_textures : item_textures, std::string(key), frame);
}

std::string resolve_effect(std::string_view effect) {
    if (effect.empty()) {
        return {};
    }
    // most effects moved to the new gui's mob_effects folder, a few newer ones only exist in textures/ui
    const std::string file = std::string(effect) + "_effect";
    std::string icon = resolve_path("textures/gui/newgui/mob_effects/" + file);
    return icon.empty() ? resolve_path("textures/ui/" + file) : icon;
}

std::string resolve_path(std::string_view path) {
    if (path.empty()) {
        return {};
    }
    if (!loaded) {
        load();
    }
    return load_path(std::string(path));
}

}
