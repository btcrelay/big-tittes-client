#pragma once

#include "engine/sdk/NativeRef.hpp"
#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "rendering/world/Humanoid.hpp"

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace bigtittes::engine::sdk::world {
struct PlayerSkin;
}

namespace bigtittes::client::feature::impl::player {

class Blink final : public Base {
public:
    Blink();

    [[nodiscard]] std::string simple_suffix() const override;
    void render() override;

    [[nodiscard]] bool bi_directional() const {
        return direction_.index() == 1;
    }
    [[nodiscard]] bool breadcrumbs() const {
        return breadcrumbs_.value();
    }
    [[nodiscard]] bool spawn_fake() const {
        return spawn_fake_.value();
    }
    [[nodiscard]] bool auto_send() const {
        return auto_send_.value();
    }
    [[nodiscard]] int send_threshold() const {
        return static_cast<int>(send_threshold_.value());
    }

    // the hook publishes how many packets it holds and the breadcrumb trail it laid
    void publish(int choked, std::vector<std::array<float, 3>> trail);
    void show_local_fake(engine::sdk::LocalPlayer owner, const std::array<float, 3>& feet, float height, float pitch, float yaw,
                         std::shared_ptr<const engine::sdk::world::PlayerSkin> skin);
    void clear_local_fake();

protected:
    void on_enable() override;
    void on_disable() override;

private:
    setting::Mode direction_{*this, "direction", "Direction", {"Outgoing only", "Bi-directional"}};
    setting::Boolean breadcrumbs_{*this, "breadcrumbs", "Breadcrumbs", false};
    setting::Boolean spawn_fake_{*this, "spawn_fake", "Spawn fake", false};
    setting::Boolean auto_send_{*this, "auto_send", "Auto send", false};
    setting::Number send_threshold_{*this, "send_threshold", "Send threshold", 50.0, 0.0, 100.0, 1.0};

    std::atomic<int> choked_{0};
    mutable std::mutex mutex_;
    std::vector<std::array<float, 3>> trail_;
    struct LocalFake {
        engine::sdk::LocalPlayer owner;
        std::array<float, 3> feet;
        float height;
        rendering::world::humanoid::Pose pose;
        std::shared_ptr<const engine::sdk::world::PlayerSkin> skin;
    };
    std::optional<LocalFake> local_fake_;
};

}
