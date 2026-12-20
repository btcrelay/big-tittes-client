#include "modules/Manager.hpp"

#include <algorithm>

namespace bigtittes::client::feature {
namespace {

std::vector<Manager::Factory>& factories() {
    static std::vector<Manager::Factory> list;
    return list;
}

}

Manager& Manager::instance() {
    static Manager manager;
    return manager;
}

void Manager::add_factory(Factory factory) {
    factories().push_back(factory);
}

void Manager::init() {
    if (initialized_) {
        return;
    }

    std::vector<std::unique_ptr<Base>> pending;
    pending.reserve(factories().size());
    for (auto factory : factories()) {
        pending.push_back(factory());
    }

    std::sort(pending.begin(), pending.end(), [](const auto& left, const auto& right) {
        if (left->category() != right->category()) {
            return left->category() < right->category();
        }
        return left->name() < right->name();
    });
    features_ = std::move(pending);
    initialized_.store(true, std::memory_order_release);
}

void Manager::render() {
    for (const auto& feature : features_) {
        if (feature->is_enabled()) {
            feature->render();
        }
    }
}

void Manager::unload() {
    for (const auto& feature : features_) {
        feature->on_unload();
    }
}

std::span<const std::unique_ptr<Base>> Manager::features() const {
    return features_;
}

}
