#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

#include <atomic>
#include <mutex>

namespace bigtittes::client::feature::impl::visual {

class Chams final : public Base {
public:
    struct Style {
        setting::Color::Value color{};
        float speed = 1.0F;
        int material = 0;
        bool enabled = false;
        bool self = false;
        bool items = false;
        bool outline = false;
        bool glow = true;
        bool through_walls = true;
    };

    Chams();
    void render() override;
    [[nodiscard]] std::string simple_suffix() const override;
    [[nodiscard]] Style style() const;
    void set_backend_ready(bool ready) {
        backend_ready_.store(ready, std::memory_order_release);
    }

private:
    void on_enable() override;
    void on_disable() override;
    void publish();

    setting::Mode material_{*this, "material", "Material", {"Satin", "Topographic", "Nebula", "Chrome", "Lava"}};
    setting::Color color_{*this, "color", "Color", {0.96F, 0.18F, 0.68F, 1.0F}};
    setting::Boolean self_{*this, "self", "Self", false};
    setting::Boolean outline_{*this, "outline", "Outline", false};
    setting::Boolean glow_{*this, "glow", "Glow", true};
    setting::Boolean items_{*this, "items", "Items", false};
    setting::Boolean through_walls_{*this, "through_walls", "Through walls", true};
    setting::Number speed_{*this, "speed", "Speed", 0.7, 0.1, 3.0, 0.1};
    std::atomic<bool> backend_ready_{false};
    mutable std::mutex mutex_;
    Style style_;
};

}
