#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"
#include "engine/sdk/world/BlockActors.hpp"

#include <chrono>
#include <mutex>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

class StorageESP final : public Base {
public:
    StorageESP();

    void render() override;
    // the storage blocks seen this game tick, from the game thread
    void publish(std::vector<engine::sdk::world::Storage> found);

private:
    setting::Boolean outline_open_{*this, "outline_open", "Outline open", true};
    setting::Boolean render_chests_{*this, "render_chests", "Render Chests", true};
    setting::Color chest_color_{
        *this, "chest_color", "Chest Color", {1.0F / 255.0F, 1.0F, 146.0F / 255.0F, 100.0F / 255.0F}};
    setting::Boolean render_trapped_{*this, "render_trapped_chests", "Render Trapped Chests", true};
    setting::Color trapped_color_{*this, "trapped_chest_color", "Chest Color", {1.0F, 0.0F, 0.0F, 100.0F / 255.0F}};
    setting::Boolean render_ender_{*this, "render_enderchests", "Render Enderchests", false};
    setting::Color ender_color_{*this,
                                "ender_chest_color",
                                "Ender Chest Color",
                                {126.0F / 255.0F, 21.0F / 255.0F, 156.0F / 255.0F, 100.0F / 255.0F}};
    setting::Boolean render_hopper_{*this, "render_hopper", "Render Hopper", false};
    setting::Color hopper_color_{
        *this, "hopper_color", "Hopper Color", {138.0F / 255.0F, 138.0F / 255.0F, 138.0F / 255.0F, 1.0F}};
    setting::Boolean render_furnace_{*this, "render_furnace", "Render Furnace", false};
    setting::Color furnace_color_{
        *this, "furnace_color", "Furnace Color", {90.0F / 255.0F, 90.0F / 255.0F, 90.0F / 255.0F, 1.0F}};
    setting::Boolean render_dispenser_{*this, "render_dispenser", "Render Dispenser", false};
    setting::Color dispenser_color_{
        *this, "dispenser_color", "Dispenser Color", {1.0F / 255.0F, 20.0F / 255.0F, 200.0F / 255.0F, 100.0F / 255.0F}};
    setting::Boolean render_dropper_{*this, "render_dropper", "Render Dropper", false};
    setting::Color dropper_color_{
        *this, "dropper_color", "Dropper Color", {70.0F / 255.0F, 200.0F / 255.0F, 200.0F / 255.0F, 100.0F / 255.0F}};

    std::mutex found_mutex_;
    std::vector<engine::sdk::world::Storage> found_;
    std::chrono::steady_clock::time_point found_at_{};
};

}
