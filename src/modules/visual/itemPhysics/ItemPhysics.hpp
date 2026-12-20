#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Number.hpp"

#include <atomic>

namespace bigtittes::client::feature::impl::visual {

class ItemPhysics final : public Base {
public:
    ItemPhysics();
    void render() override;

    [[nodiscard]] float scale() const {
        return render_scale_.load(std::memory_order_relaxed);
    }

private:
    static constexpr float kDefaultScale = 1.4F;
    setting::Number scale_{*this, "scale", "Scale", kDefaultScale, 0.5, 2.5, 0.1, "x"};
    std::atomic<float> render_scale_{kDefaultScale};
};

}
