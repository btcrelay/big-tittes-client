#include "modules/hud/replay/Footage.hpp"

#ifdef BIGTITTES_REPLAY_TURBO_JPEG
#include <turbojpeg.h>
#else
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>
#endif

#include <algorithm>
#include <cstring>
#include <memory>
#include <utility>

namespace bigtittes::replay {
namespace {

constexpr int kWeight = 256;

bool valid_size(int width, int height) {
    return width > 0 && height > 0 && width <= kFootageWidth && height <= kFootageHeight;
}

#ifdef BIGTITTES_REPLAY_TURBO_JPEG
using Jpeg = std::unique_ptr<void, decltype(&tj3Destroy)>;

bool decode_jpeg(const std::vector<std::uint8_t>& bytes, Image& image) {
    const Jpeg decoder{tj3Init(TJINIT_DECOMPRESS), tj3Destroy};
    if (!decoder || tj3DecompressHeader(decoder.get(), bytes.data(), bytes.size()) < 0)
        return false;
    const int width = tj3Get(decoder.get(), TJPARAM_JPEGWIDTH);
    const int height = tj3Get(decoder.get(), TJPARAM_JPEGHEIGHT);
    if (!valid_size(width, height))
        return false;
    Image decoded{width, height, std::vector<Color>(static_cast<std::size_t>(width) * height)};
    if (tj3Decompress8(decoder.get(), bytes.data(), bytes.size(),
                       reinterpret_cast<unsigned char*>(decoded.pixels.data()), 0, TJPF_RGBA) < 0)
        return false;
    image = std::move(decoded);
    return true;
}

bool encode_jpeg(const Image& image, std::vector<std::uint8_t>& jpeg) {
    const Jpeg encoder{tj3Init(TJINIT_COMPRESS), tj3Destroy};
    if (!encoder || tj3Set(encoder.get(), TJPARAM_SUBSAMP, TJSAMP_420) < 0)
        return false;
    for (const int quality : {90, 82, 72, 60}) {
        unsigned char* compressed = nullptr;
        std::size_t size = 0;
        tj3Set(encoder.get(), TJPARAM_QUALITY, quality);
        const auto result = tj3Compress8(encoder.get(), reinterpret_cast<const unsigned char*>(image.pixels.data()),
                                         image.width, 0, image.height, TJPF_RGBA, &compressed, &size);
        const std::unique_ptr<unsigned char, decltype(&tj3Free)> buffer{compressed, tj3Free};
        if (result == 0 && size != 0 && size <= kMaxFootageFrameBytes) {
            jpeg.assign(compressed, compressed + size);
            return true;
        }
    }
    return false;
}
#else
bool decode_jpeg(const std::vector<std::uint8_t>& bytes, Image& image) {
    const auto size = static_cast<int>(bytes.size());
    int width = 0, height = 0, channels = 0;
    if (!stbi_info_from_memory(bytes.data(), size, &width, &height, &channels) || !valid_size(width, height))
        return false;
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels{
        stbi_load_from_memory(bytes.data(), size, &width, &height, &channels, 4), stbi_image_free};
    if (!pixels)
        return false;
    image.width = width;
    image.height = height;
    image.pixels.resize(static_cast<std::size_t>(width) * height);
    std::memcpy(image.pixels.data(), pixels.get(), image.pixels.size() * sizeof(Color));
    return true;
}

bool encode_jpeg(const Image& image, std::vector<std::uint8_t>& jpeg) {
    const auto write = [](void* context, void* bytes, int size) {
        auto& output = *static_cast<std::vector<std::uint8_t>*>(context);
        const auto* data = static_cast<const std::uint8_t*>(bytes);
        output.insert(output.end(), data, data + size);
    };
    return stbi_write_jpg_to_func(write, &jpeg, image.width, image.height, 4, image.pixels.data(), 90) &&
        jpeg.size() <= kMaxFootageFrameBytes;
}
#endif

struct Sample {
    int first, second, weight;
};

Sample sample_axis(int pixel, int source, int destination) {
    const auto at = std::clamp((pixel + 0.5) * source / destination - 0.5, 0.0, source - 1.0);
    const auto first = static_cast<int>(at);
    return {first, std::min(first + 1, source - 1), static_cast<int>((at - first) * kWeight + 0.5)};
}

}

bool use_footage(const Clip& clip) {
    return clip.edit.mode == CameraMode::pov && clip.footage.size() >= 2;
}

const FootageFrame* footage_at(const Clip& clip, double time) {
    if (clip.footage.empty())
        return nullptr;
    const auto next = std::upper_bound(clip.footage.begin(), clip.footage.end(), time,
                                      [](double at, const FootageFrame& frame) { return at < frame.time; });
    return next == clip.footage.begin() ? &clip.footage.front() : &*std::prev(next);
}

bool decode_footage(const FootageFrame& frame, bool hide_modules, Image& image) {
    const auto& bytes = hide_modules || frame.with_modules.empty() ? frame.game : frame.with_modules;
    return !bytes.empty() && bytes.size() <= kMaxFootageFrameBytes && decode_jpeg(bytes, image);
}

bool encode_footage(const Image& image, std::vector<std::uint8_t>& jpeg) {
    jpeg.clear();
    return valid_size(image.width, image.height) &&
        image.pixels.size() == static_cast<std::size_t>(image.width) * image.height && encode_jpeg(image, jpeg);
}

Image resample_footage(const std::uint8_t* pixels, int width, int height, std::size_t pitch, bool bgra,
                       int output_width, int output_height) {
    Image out{output_width, output_height, std::vector<Color>(static_cast<std::size_t>(output_width) * output_height)};
    if (width == output_width && height == output_height) {
        for (int y = 0; y < height; ++y) {
            const auto* input = pixels + y * pitch;
            auto* row = out.pixels.data() + static_cast<std::size_t>(y) * width;
            for (int x = 0; x < width; ++x, input += 4) {
                row[x] = static_cast<Color>(input[bgra ? 2 : 0]) | (static_cast<Color>(input[1]) << 8) |
                    (static_cast<Color>(input[bgra ? 0 : 2]) << 16) | 0xFF000000U;
            }
        }
        return out;
    }

    std::vector<Sample> columns;
    columns.reserve(output_width);
    for (int x = 0; x < output_width; ++x)
        columns.push_back(sample_axis(x, width, output_width));
    for (int y = 0; y < output_height; ++y) {
        const auto row = sample_axis(y, height, output_height);
        const auto* top = pixels + row.first * pitch;
        const auto* bottom = pixels + row.second * pitch;
        auto* output = out.pixels.data() + static_cast<std::size_t>(y) * output_width;
        for (const auto& column : columns) {
            const auto channel = [&](int index) {
                const int left = column.first * 4 + index, right = column.second * 4 + index;
                const int upper = top[left] * (kWeight - column.weight) + top[right] * column.weight;
                const int lower = bottom[left] * (kWeight - column.weight) + bottom[right] * column.weight;
                return static_cast<Color>((upper * (kWeight - row.weight) + lower * row.weight + 32768) >> 16);
            };
            *output++ = channel(bgra ? 2 : 0) | (channel(1) << 8) | (channel(bgra ? 0 : 2) << 16) | 0xFF000000U;
        }
    }
    return out;
}

}
