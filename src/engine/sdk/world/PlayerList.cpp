#include "engine/sdk/world/PlayerList.hpp"

#include "engine/abi/Map.hpp"
#include "engine/abi/String.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <array>

namespace bigtittes::engine::sdk::world {
namespace {

constexpr std::size_t kMaxEntries = 512;
constexpr std::size_t kMaxName = 64;
constexpr std::uint32_t kMaxSkinDimension = 128;
constexpr std::size_t kBytesPerPixel = 4;

bool read_face(std::uintptr_t pair, std::array<std::uint8_t, 8 * 8 * 4>& face,
               std::shared_ptr<const PlayerSkin>* full_skin) {
    std::uintptr_t skin = 0;
    if (!entity::read_bytes(pair + layout::PlayerList::EntrySkin, &skin, sizeof(skin)) || skin == 0) {
        return false;
    }

    const std::uintptr_t image = skin + layout::PlayerList::SkinImage;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uintptr_t bytes = 0;
    std::uint64_t byte_count = 0;
    const bool readable = entity::read_bytes(image + layout::PlayerList::SkinImageWidth, &width, sizeof(width)) &&
        entity::read_bytes(image + layout::PlayerList::SkinImageHeight, &height, sizeof(height)) &&
        entity::read_bytes(image + layout::PlayerList::SkinImageBytes, &bytes, sizeof(bytes)) &&
        entity::read_bytes(image + layout::PlayerList::SkinImageBytesSize, &byte_count, sizeof(byte_count));
    if (!readable || width < 64 || width > kMaxSkinDimension || (width % 64) != 0 || height < 32 ||
        height > kMaxSkinDimension || (height % 32) != 0 || bytes == 0 ||
        byte_count != static_cast<std::uint64_t>(width) * height * kBytesPerPixel) {
        return false;
    }

    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(byte_count));
    if (!entity::read_bytes(bytes, pixels.data(), pixels.size())) {
        return false;
    }

    const std::uint32_t scale = width / 64;
    if (height < 16 * scale) {
        return false;
    }
    if (full_skin != nullptr) {
        auto result = std::make_shared<PlayerSkin>();
        result->width = width;
        result->height = height;
        result->rgba = pixels;
        result->hash = 14695981039346656037ULL;
        result->hash = (result->hash ^ width) * 1099511628211ULL;
        result->hash = (result->hash ^ height) * 1099511628211ULL;
        for (const auto byte : pixels)
            result->hash = (result->hash ^ byte) * 1099511628211ULL;
        // Slim skins leave the fourth arm column transparent in the classic atlas.
        result->slim = height >= width;
        for (unsigned y = 20; y < 32 && result->slim; ++y) {
            result->slim = pixels[(static_cast<std::size_t>(y * scale) * width + 54 * scale) * 4 + 3] == 0;
        }
        *full_skin = std::move(result);
    }
    for (std::uint32_t y = 0; y < 8; ++y) {
        for (std::uint32_t x = 0; x < 8; ++x) {
            const std::uint32_t px = (8 + x) * scale;
            const std::uint32_t py = (8 + y) * scale;
            std::uint32_t sum[4]{};
            std::uint32_t samples = 0;
            for (std::uint32_t dy = 0; dy < scale; ++dy) {
                for (std::uint32_t dx = 0; dx < scale; ++dx) {
                    const std::size_t offset = (static_cast<std::size_t>(py + dy) * width + px + dx) * kBytesPerPixel;
                    for (std::size_t channel = 0; channel < kBytesPerPixel; ++channel) {
                        sum[channel] += pixels[offset + channel];
                    }
                    ++samples;
                }
            }
            const std::size_t face_offset = static_cast<std::size_t>(y * 8 + x) * kBytesPerPixel;
            for (std::size_t channel = 0; channel < kBytesPerPixel; ++channel) {
                face[face_offset + channel] = static_cast<std::uint8_t>(sum[channel] / samples);
            }

            // Java's head overlay is the top layer at (40, 8) in the 64x64 Bedrock skin atlas.
            const std::size_t hat_offset = (static_cast<std::size_t>(py) * width + (40 + x) * scale) * kBytesPerPixel;
            const std::uint8_t alpha = pixels[hat_offset + 3];
            if (alpha != 0) {
                const std::uint32_t inverse = 255 - alpha;
                for (std::size_t channel = 0; channel < 3; ++channel) {
                    face[face_offset + channel] = static_cast<std::uint8_t>(
                        (pixels[hat_offset + channel] * alpha + face[face_offset + channel] * inverse + 127) / 255);
                }
                face[face_offset + 3] =
                    static_cast<std::uint8_t>(alpha + (face[face_offset + 3] * inverse + 127) / 255);
            }
        }
    }
    return true;
}

}

std::vector<PlayerEntry> player_list(LocalPlayer local_player, bool include_skins) {
    const auto level = actor::level_of(local_player);
    std::uintptr_t manager = 0;
    if (!level || !entity::read_bytes(level.address() + layout::PlayerList::Manager, &manager, sizeof(manager)) ||
        manager == 0) {
        return {};
    }
    std::array<std::uintptr_t, kMaxEntries> pairs{};
    const std::size_t count = abi::unordered_pairs(manager, pairs);
    std::vector<PlayerEntry> players;
    players.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        PlayerEntry player;
        player.name = abi::read_string(pairs[index] + layout::PlayerList::EntryName, kMaxName);
        if (!player.name.empty()) {
            player.has_face = read_face(pairs[index], player.face_rgba, include_skins ? &player.skin : nullptr);
            players.push_back(std::move(player));
        }
    }
    return players;
}

}
