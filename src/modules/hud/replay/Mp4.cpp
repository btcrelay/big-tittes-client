#include "modules/hud/replay/Mp4.hpp"

#include "modules/hud/replay/Footage.hpp"
#include "modules/hud/replay/Render.hpp"

#define H264E_SVC_API 0
#define H264E_MAX_THREADS 0
#include "../../../../libraries/minih264/minih264e.h"

#include "../../../../libraries/minimp4/minimp4.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <fstream>
#include <utility>
#include <vector>

namespace bigtittes::replay {
namespace {

std::size_t words(int bytes) {
    return (static_cast<std::size_t>(bytes) + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t);
}

struct Rgb {
    int r, g, b;
};

Rgb channels(Color pixel) {
    return {static_cast<int>(pixel & 255), static_cast<int>((pixel >> 8) & 255),
            static_cast<int>((pixel >> 16) & 255)};
}

int luma(Rgb color) {
    return ((66 * color.r + 129 * color.g + 25 * color.b + 128) >> 8) + 16;
}

int u_chroma(Rgb sum) {
    return ((-38 * sum.r - 74 * sum.g + 112 * sum.b + 512) >> 10) + 128;
}

int v_chroma(Rgb sum) {
    return ((112 * sum.r - 94 * sum.g - 18 * sum.b + 512) >> 10) + 128;
}

}

struct Mp4::State {
    std::ofstream file;
    int width;
    int height;
    int fps;
    int stride;
    MP4E_mux_t* mux = nullptr;
    mp4_h26x_writer_t writer{};
    std::vector<std::max_align_t> persist;
    std::vector<std::max_align_t> scratch;
    std::vector<unsigned char> planar;
    H264E_run_param_t run{};
    bool good = false;

    State(const std::filesystem::path& path, int w, int h, int rate)
        : file(path, std::ios::binary | std::ios::trunc), width(w), height(h), fps(rate), stride((w + 31) & ~31) {
        if (!file || w <= 0 || h <= 0 || rate <= 0 || ((w | h) & 1))
            return;

        H264E_create_param_t params{};
        params.width = w;
        params.height = h;
        params.gop = rate * 2;
        params.const_input_flag = 1;
        params.enableNEON = 1;
        int persistent_bytes = 0;
        int scratch_bytes = 0;
        if (H264E_sizeof(&params, &persistent_bytes, &scratch_bytes) != H264E_STATUS_SUCCESS)
            return;
        persist.resize(words(persistent_bytes));
        scratch.resize(words(scratch_bytes));
        planar.resize(static_cast<std::size_t>(stride) * h * 3 / 2);
        if (H264E_init(encoder(), &params) != H264E_STATUS_SUCCESS)
            return;

        mux = MP4E_open(0, 0, &file, [](std::int64_t offset, const void* data, std::size_t length, void* context) {
            auto& out = *static_cast<std::ofstream*>(context);
            out.seekp(offset);
            out.write(static_cast<const char*>(data), static_cast<std::streamsize>(length));
            return out ? 0 : 1;
        });
        if (!mux || mp4_h26x_write_init(&writer, mux, w, h, 0) != MP4E_STATUS_OK || writer.mux_track_id < 0)
            return;

        run.encode_speed = 1;
        run.desired_frame_bytes = std::max(1500, w * h * 2 / rate);
        run.qp_min = 16;
        run.qp_max = 25;
        good = true;
    }

    ~State() {
        if (mux)
            close();
    }

    H264E_persist_t* encoder() {
        return reinterpret_cast<H264E_persist_t*>(persist.data());
    }

    bool close() {
        mp4_h26x_write_close(&writer);
        const int result = MP4E_close(std::exchange(mux, nullptr));
        file.close();
        return result == MP4E_STATUS_OK && static_cast<bool>(file);
    }

    bool encode(const Image& image) {
        if (!good || image.width <= 0 || image.height <= 0 ||
            image.pixels.size() != static_cast<std::size_t>(image.width) * image.height)
            return false;

        auto* y_plane = planar.data();
        // The chroma stride needs SIMD alignment even at 854 × 480.
        const int chroma_stride = stride / 2;
        auto* u_plane = y_plane + stride * height;
        auto* v_plane = u_plane + chroma_stride * (height / 2);
        // Fit the recorded viewport in the output without stretching an ultrawide or portrait frame.
        const double scale = std::min(static_cast<double>(width) / image.width,
                                      static_cast<double>(height) / image.height);
        const int picture_width = std::clamp(static_cast<int>(image.width * scale), 1, width);
        const int picture_height = std::clamp(static_cast<int>(image.height * scale), 1, height);
        const int left = (width - picture_width) / 2;
        const int top = (height - picture_height) / 2;
        const Image* picture = &image;
        Image resized;
        if (picture_width != image.width || picture_height != image.height) {
            resized = resample_footage(reinterpret_cast<const std::uint8_t*>(image.pixels.data()), image.width,
                                       image.height, static_cast<std::size_t>(image.width) * sizeof(Color),
                                       false, picture_width, picture_height);
            picture = &resized;
        }
        const auto color_at = [&](int x, int y) {
            if (x < left || x >= left + picture_width || y < top || y >= top + picture_height)
                return Rgb{};
            return channels(picture->pixels[(y - top) * picture_width + (x - left)]);
        };
        for (int y = 0; y < height; y += 2) {
            for (int x = 0; x < width; x += 2) {
                Rgb sum{};
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        const auto pixel = color_at(x + dx, y + dy);
                        y_plane[(y + dy) * stride + x + dx] = static_cast<unsigned char>(luma(pixel));
                        sum.r += pixel.r;
                        sum.g += pixel.g;
                        sum.b += pixel.b;
                    }
                }
                const int uv = (y / 2) * chroma_stride + x / 2;
                u_plane[uv] = static_cast<unsigned char>(u_chroma(sum));
                v_plane[uv] = static_cast<unsigned char>(v_chroma(sum));
            }
        }

        H264E_io_yuv_t input{{y_plane, u_plane, v_plane}, {stride, chroma_stride, chroma_stride}};
        unsigned char* data = nullptr;
        int size = 0;
        const int result = H264E_encode(encoder(), reinterpret_cast<H264E_scratch_t*>(scratch.data()),
                                        &run, &input, &data, &size);
        return result == H264E_STATUS_SUCCESS && size > 0 &&
            mp4_h26x_write_nal(&writer, data, size, 90000 / fps) == MP4E_STATUS_OK;
    }
};

Mp4::Mp4(const std::filesystem::path& path, int width, int height, int fps)
    : state_(std::make_unique<State>(path, width, height, fps)) {
}

Mp4::~Mp4() = default;

bool Mp4::ready() const {
    return state_->good && state_->mux;
}

bool Mp4::frame(const Image& image) {
    return state_->encode(image);
}

bool Mp4::finish() {
    return ready() && state_->close();
}

}
