#pragma once

#include "modules/Base.hpp"

#include <atomic>
#include <memory>
#include <span>
#include <type_traits>
#include <vector>

namespace bigtittes::client::feature {

// a per-type address, unique and stable, that stands in for RTTI's type identity
template <typename T>
[[nodiscard]] const void* feature_type_tag() {
    static const char marker = 0;
    return &marker;
}

class Manager {
public:
    using Factory = std::unique_ptr<Base> (*)();

    static Manager& instance();
    static void add_factory(Factory factory);

    void init();
    void render();
    void unload();

    [[nodiscard]] std::span<const std::unique_ptr<Base>> features() const;

    template <typename T>
    [[nodiscard]] T* find() const {
        static_assert(std::is_base_of_v<Base, T>);
        if (!initialized_.load(std::memory_order_acquire)) {
            return nullptr;
        }
        // The registry is immutable after init. Function-local initialization
        // synchronizes the first lookup across the game and render threads.
        static T* const cached = [this]() -> T* {
            for (const auto& feature : features_) {
                if (feature->type_tag() == feature_type_tag<T>()) {
                    return static_cast<T*>(feature.get());
                }
            }
            return nullptr;
        }();
        return cached;
    }

    // the feature, or nullptr when it's missing or switched off
    template <typename T>
    [[nodiscard]] T* enabled() const {
        T* feature = find<T>();
        return feature != nullptr && feature->is_enabled() ? feature : nullptr;
    }

private:
    Manager() = default;

    std::vector<std::unique_ptr<Base>> features_;
    std::atomic_bool initialized_ = false;
};

template <typename T>
struct Registration {
    static_assert(std::is_base_of_v<Base, T>);

    Registration() {
        Manager::add_factory([]() -> std::unique_ptr<Base> {
            auto feature = std::make_unique<T>();
            feature->set_type_tag(feature_type_tag<T>());
            return feature;
        });
    }
};

}
