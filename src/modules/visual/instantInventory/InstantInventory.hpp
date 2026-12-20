#pragma once

#include "modules/Base.hpp"

#include <atomic>

namespace bigtittes::client::feature::impl::visual {

class InstantInventory final : public Base {
public:
    InstantInventory();

    [[nodiscard]] bool available() const override;
    [[nodiscard]] bool active() const {
        return active_.load();
    }

private:
    void on_enable() override {
        active_.store(true);
    }
    void on_disable() override {
        active_.store(false);
    }

    std::atomic_bool active_{false};
};

}
