#include "modules/hud/replay/Export.hpp"

#include "modules/hud/replay/BedrockWorld.hpp"
#include "modules/hud/replay/Footage.hpp"
#include "modules/hud/replay/Mp4.hpp"

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <utility>

namespace bigtittes::replay {
namespace {

bool publish(const std::filesystem::path& temporary, const std::filesystem::path& destination, std::string& message) {
    std::error_code error;
    std::filesystem::rename(temporary, destination, error);
    if (!error)
        return true;
    message = "Could not move the export into the library. " + error.message();
    return false;
}

}

bool ExportJob::start(std::filesystem::path path, const Clip& clip, ExportOptions options) {
    if (state().running || clip.frames.empty() || clip.edit.out <= clip.edit.in)
        return false;
    if (worker_.joinable())
        worker_.join();

    options.width = std::clamp(options.width, 320, 1920) & ~1;
    options.height = std::clamp(options.height, 180, 1080) & ~1;
    options.fps = std::clamp(options.fps, 24, 60);
    canceled_.store(false, std::memory_order_relaxed);
    {
        std::lock_guard lock(mutex_);
        state_ = {true, 0, "Rendering video", path};
    }
    try {
        worker_ = std::thread([this, destination = std::move(path), clip, options] {
            auto temporary = destination;
            temporary += ".writing";
            std::string message;
            bool complete = false;
            try {
                std::error_code error;
                std::filesystem::create_directories(destination.parent_path(), error);
                const double span = static_cast<double>(clip.edit.out - clip.edit.in);
                const double frame_time = 1000.0 * clip.edit.speed / options.fps;
                const auto frames = static_cast<std::uint32_t>(std::ceil(span / frame_time));
                const bool recorded = use_footage(clip);
                Scene scene;
                if (!recorded)
                    scene.load(clip);
                Image recorded_image;
                const FootageFrame* last_decoded = nullptr;
                Mp4 video(temporary, options.width, options.height, options.fps);
                std::uint32_t frame = 0;
                for (; frame < frames && !canceled_.load(std::memory_order_relaxed); ++frame) {
                    const auto time = std::min<double>(clip.edit.out, clip.edit.in + frame * frame_time);
                    const Image* image = nullptr;
                    if (recorded) {
                        const auto* source = footage_at(clip, time);
                        if (!source || (source != last_decoded &&
                                        !decode_footage(*source, clip.edit.hide_modules, recorded_image))) {
                            message = "Recorded frames are missing from the selected range.";
                            break;
                        }
                        last_decoded = source;
                        image = &recorded_image;
                    } else {
                        scene.seek(static_cast<Time>(time));
                        const auto sample = evaluate(clip, time);
                        const auto camera = camera_at(clip.edit, sample, time);
                        image = &scene.render(sample, camera, options.width, options.height,
                                              clip.edit.mode == CameraMode::pov, clip.edit.hide_actors);
                    }
                    if (!video.ready() || !video.frame(*image)) {
                        message = "Video export stopped. Check storage space or choose a shorter range.";
                        break;
                    }
                    std::lock_guard lock(mutex_);
                    state_.progress = static_cast<float>(frame + 1) / frames;
                }
                if (frame == frames) {
                    if (video.finish()) {
                        complete = publish(temporary, destination, message);
                        if (complete)
                            message = "MP4 saved";
                    } else {
                        message = "Could not finalize the video.";
                    }
                } else if (canceled_.load(std::memory_order_relaxed)) {
                    message = "Export canceled";
                }
            } catch (const std::exception&) {
                message = "Video export failed.";
            }
            if (!complete) {
                std::error_code ignored;
                std::filesystem::remove(temporary, ignored);
            }
            std::lock_guard lock(mutex_);
            state_.running = false;
            state_.message = std::move(message);
        });
    } catch (const std::exception&) {
        std::lock_guard lock(mutex_);
        state_.running = false;
        state_.message = "Could not start the video exporter.";
        return false;
    }
    return true;
}

bool ExportJob::start_world(std::filesystem::path path, const Clip& clip) {
    if (state().running || clip.frames.size() < 2)
        return false;
    if (worker_.joinable())
        worker_.join();

    canceled_.store(false, std::memory_order_relaxed);
    {
        std::lock_guard lock(mutex_);
        state_ = {true, 0, "Packaging Bedrock world", path};
    }
    try {
        worker_ = std::thread([this, destination = std::move(path), clip] {
            auto pending = destination;
            pending += ".pending";
            std::string message;
            bool complete = false;
            if (save_bedrock_world(pending, clip, message)) {
                if (canceled_.load(std::memory_order_relaxed)) {
                    message = "Export canceled";
                } else if (publish(pending, destination, message)) {
                    complete = true;
                    message = "Bedrock world saved";
                }
            }
            if (!complete) {
                std::error_code ignored;
                std::filesystem::remove(pending, ignored);
            }
            std::lock_guard lock(mutex_);
            state_.running = false;
            state_.progress = complete ? 1.0F : 0.0F;
            state_.message = std::move(message);
        });
    } catch (const std::exception&) {
        std::lock_guard lock(mutex_);
        state_.running = false;
        state_.message = "Could not start the world exporter.";
        return false;
    }
    return true;
}

void ExportJob::cancel() {
    canceled_.store(true, std::memory_order_relaxed);
}

void ExportJob::stop() {
    cancel();
    if (worker_.joinable())
        worker_.join();
}

ExportState ExportJob::state() const {
    std::lock_guard lock(mutex_);
    return state_;
}

bool save_still(const std::filesystem::path& path, const Image& image, std::string& error) {
    error.clear();
    if (image.width <= 0 || image.height <= 0 ||
        image.pixels.size() != static_cast<std::size_t>(image.width) * image.height) {
        error = "There is no replay frame to save.";
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    auto temporary = path;
    temporary += ".writing";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    const auto emit = [](void* opaque, void* data, int size) {
        static_cast<std::ofstream*>(opaque)->write(static_cast<const char*>(data), size);
    };
    const bool encoded =
        file && stbi_write_png_to_func(emit, &file, image.width, image.height, 4, image.pixels.data(), image.width * 4);
    file.close();
    if (encoded && file && publish(temporary, path, error))
        return true;
    if (error.empty())
        error = "Could not write the still image.";
    std::filesystem::remove(temporary, ec);
    return false;
}

}
