#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::overlay {

class Replay final : public Base {
public:
    Replay();
    [[nodiscard]] bool bind_activates() const override {
        return true;
    }
    void bind_input(bool pressed) override;
    void render() override;
    void on_unload() override;

private:
    void on_enable() override;
    void on_disable() override;

    setting::Number buffer_seconds_{*this, "buffer_seconds", "Replay buffer", 60, 15, 120, 5, "s"};
};

}
