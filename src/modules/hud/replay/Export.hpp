#pragma once

#include "modules/hud/replay/Render.hpp"

#include <atomic>
#include <mutex>
#include <thread>

namespace bigtittes::replay {

struct ExportOptions {
    int width = 1280;
    int height = 720;
    int fps = 30;
};

struct ExportState {
    bool running = false;
    float progress = 0;
    std::string message;
    std::filesystem::path destination;
};

class ExportJob {
public:
    bool start(std::filesystem::path destination, const Clip& clip, ExportOptions options);
    bool start_world(std::filesystem::path destination, const Clip& clip);
    void cancel();
    void stop();
    [[nodiscard]] ExportState state() const;

private:
    std::thread worker_;
    mutable std::mutex mutex_;
    ExportState state_;
    std::atomic_bool canceled_{false};
};

[[nodiscard]] bool save_still(const std::filesystem::path& path, const Image& image, std::string& error);

}
