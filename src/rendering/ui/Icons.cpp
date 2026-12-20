#include "rendering/ui/Icons.hpp"

#include "rendering/ui/Assets.hpp"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_NO_STDIO
#include <stb_image.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace bigtittes::rendering::ui::icons {
namespace {

struct Level {
    ImFontAtlasRectId rect = ImFontAtlasRectId_Invalid;
    int height = 0;
};

struct Entry {
    int width = 0;
    int height = 0;
    std::vector<Level> levels;
};

struct Image {
    int width = 0;
    int height = 0;
    std::vector<float> pixels;
};

ImFontAtlas* owner = nullptr;
ImFontAtlasRect rect_pixels;
std::map<std::string, Entry, std::less<>> entries;

Image premultiply(const stbi_uc* source, int width, int height) {
    Image image{width, height, std::vector<float>(static_cast<std::size_t>(width) * height * 4)};
    for (std::size_t index = 0; index < image.pixels.size(); index += 4) {
        const float alpha = source[index + 3] / 255.0F;
        for (std::size_t channel = 0; channel < 3; ++channel) {
            image.pixels[index + channel] = source[index + channel] / 255.0F * alpha;
        }
        image.pixels[index + 3] = alpha;
    }
    return image;
}

Image halve(const Image& source) {
    Image image{std::max(1, source.width / 2), std::max(1, source.height / 2), {}};
    image.pixels.assign(static_cast<std::size_t>(image.width) * image.height * 4, 0.0F);
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            for (int channel = 0; channel < 4; ++channel) {
                float sum = 0.0F;
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        const int sx = std::min(source.width - 1, x * 2 + dx);
                        const int sy = std::min(source.height - 1, y * 2 + dy);
                        sum += source.pixels[(static_cast<std::size_t>(sy) * source.width + sx) * 4 + channel];
                    }
                }
                image.pixels[(static_cast<std::size_t>(y) * image.width + x) * 4 + channel] = sum * 0.25F;
            }
        }
    }
    return image;
}

bool upload(ImFontAtlas* atlas, const Image& image, Level& level) {
    ImFontAtlasRect rect;
    level.rect = atlas->AddCustomRect(image.width, image.height, &rect);
    if (level.rect == ImFontAtlasRectId_Invalid || atlas->TexData->Format != ImTextureFormat_RGBA32) {
        return false;
    }
    level.height = image.height;
    rect_pixels = rect;
    for (int y = 0; y < image.height; ++y) {
        auto* row = static_cast<unsigned char*>(atlas->TexData->GetPixelsAt(rect.x, rect.y + y));
        for (int x = 0; x < image.width; ++x) {
            const float* pixel = &image.pixels[(static_cast<std::size_t>(y) * image.width + x) * 4];
            const float alpha = pixel[3];
            for (int channel = 0; channel < 3; ++channel) {
                const float straight = alpha > 0.0F ? pixel[channel] / alpha : 0.0F;
                row[x * 4 + channel] = static_cast<unsigned char>(std::min(1.0F, straight) * 255.0F + 0.5F);
            }
            row[x * 4 + 3] = static_cast<unsigned char>(alpha * 255.0F + 0.5F);
        }
    }
    return true;
}

bool add_entry(ImFontAtlas* atlas, std::string name, const unsigned char* rgba, int width, int height, bool live) {
    Entry entry{width, height, {}};
    Image image = premultiply(rgba, width, height);
    while (true) {
        Level level;
        if (!upload(atlas, image, level)) {
            break;
        }
        if (live) {
            ImFontAtlasTextureBlockQueueUpload(atlas, atlas->TexData, rect_pixels.x, rect_pixels.y, rect_pixels.w,
                                               rect_pixels.h);
        }
        entry.levels.push_back(level);
        if (image.width <= 4 || image.height <= 4) {
            break;
        }
        image = halve(image);
    }
    if (entry.levels.empty()) {
        return false;
    }
    entries[std::move(name)] = std::move(entry);
    return true;
}

}

bool add(std::string_view name, const unsigned char* rgba, int width, int height) {
    return owner != nullptr && add_entry(owner, std::string(name), rgba, width, height, true);
}

bool has(std::string_view name) {
    return entries.find(name) != entries.end();
}

void load(ImFontAtlas* atlas) {
    owner = atlas;
    atlas->TexPixelsUseColors = true;
    for (const auto& asset : assets::icons()) {
        int width = 0;
        int height = 0;
        int channels = 0;
        stbi_uc* pixels = stbi_load_from_memory(asset.data.data(), static_cast<int>(asset.data.size()), &width, &height,
                                                &channels, 4);
        if (pixels == nullptr) {
            continue;
        }

        add_entry(atlas, std::string(asset.name), pixels, width, height, false);
        stbi_image_free(pixels);
    }
}

bool find(std::string_view name, Icon& out, float drawn_height) {
    const auto match = entries.find(name);
    if (owner == nullptr || match == entries.end()) {
        return false;
    }

    const Entry& entry = match->second;
    // the mip level has to cover the drawn size in pixels, not points, or retina screens get a blurry one
    drawn_height *= std::max(1.0F, ImGui::GetIO().DisplayFramebufferScale.y);
    const Level* chosen = &entry.levels.front();
    for (const Level& level : entry.levels) {
        if (static_cast<float>(level.height) < drawn_height) {
            break;
        }
        chosen = &level;
    }

    ImFontAtlasRect rect;
    if (!owner->GetCustomRect(chosen->rect, &rect)) {
        return false;
    }
    out = {rect.uv0, rect.uv1, static_cast<float>(entry.width), static_cast<float>(entry.height)};
    return true;
}

}
