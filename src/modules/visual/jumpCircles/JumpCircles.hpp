#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/visual/jumpCircles/Sonar.hpp"
#include "modules/visual/jumpCircles/Propagation.hpp"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

class JumpCircles final : public Base {
public:
    using Point = engine::logic::jump_circles::Point;
    using Surface = engine::logic::jump_circles::Surface;
    JumpCircles();
    ~JumpCircles() override;
    void render() override;
    void on_unload() override;
    void set_world(std::uintptr_t world);
    void spawn(const Point& center, std::shared_ptr<const std::vector<Surface>> surfaces);
    [[nodiscard]] float radius() const {
        return static_cast<float>(radius_.value());
    }
    [[nodiscard]] std::string simple_suffix() const override {
        return std::string(mode_.value());
    }

private:
    using Clock = std::chrono::steady_clock;
    struct Pulse {
        Point center{};
        Clock::time_point born;
        float radius = 0.0F;
        float duration = 0.0F;
        std::shared_ptr<const std::vector<Surface>> surfaces;
        std::shared_ptr<const engine::logic::jump_circles::Propagation> propagation;
    };
    // a jump the worker still has to turn into a pulse
    struct Job {
        Point center{};
        Clock::time_point born;
        float radius = 0.0F;
        float duration = 0.0F;
        std::uintptr_t world = 0;
        std::shared_ptr<const std::vector<Surface>> surfaces;
    };
    void on_disable() override;
    void work();

    setting::Mode mode_{*this, "mode", "Mode", {"Sonar"}};
    setting::Color color_{*this, "color", "Color", {1.0F, 0.16F, 0.55F, 0.9F}};
    setting::Number radius_{*this, "radius", "Radius", 6.0, 2.0, 16.0, 0.5, " blocks"};
    setting::Number duration_{*this, "duration", "Duration", 3.0, 0.8, 5.0, 0.1, "s"};
    std::mutex mutex_;
    std::uintptr_t world_ = 0;
    std::vector<Pulse> pulses_;
    // the wave's path over the blocks takes tens of milliseconds to work out, far too long for the game thread
    std::thread worker_;
    std::condition_variable jobs_ready_;
    std::deque<Job> jobs_;
    bool stopping_ = false;
};

}
