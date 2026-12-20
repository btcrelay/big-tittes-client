#pragma once

#include "modules/Base.hpp"
#include "engine/sdk/actor/Inventory.hpp"

#include <array>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

[[nodiscard]] std::string shulker_block_name(std::string_view name);

class ShulkerPreview final : public Base {
public:
    using Position = std::array<int, 3>;
    using Items = std::array<engine::sdk::actor::HeldItem, 27>;

    ShulkerPreview();
    void remember(std::uintptr_t world, Position position, Items items);
    void target(std::uintptr_t world, const Position* position, std::string_view block_name = {});
    void render() override;

private:
    void on_disable() override;
    struct Entry {
        Position position;
        Items items;
    };
    std::mutex mutex_;
    std::uintptr_t world_ = 0;
    std::vector<Entry> entries_;
    Position target_{};
    std::string target_block_;
    bool has_target_ = false;
};

}
