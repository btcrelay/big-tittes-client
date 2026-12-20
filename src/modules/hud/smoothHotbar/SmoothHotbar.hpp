#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Number.hpp"

#include <atomic>

namespace bigtittes::client::feature::impl::overlay {

class SmoothHotbar final : public Base {
public:
    SmoothHotbar();
    void render() override;

    [[nodiscard]] float duration_ms() const {
        return render_duration_ms_.load(std::memory_order_relaxed);
    }

private:
    static constexpr float kDefaultDurationMs = 1000.0F;
    setting::Number duration_{*this, "duration", "Duration", kDefaultDurationMs, 50.0, 1500.0, 10.0, "ms"};
    std::atomic<float> render_duration_ms_{kDefaultDurationMs};
};

}
