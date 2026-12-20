#pragma once

#include <array>
#include <string_view>

namespace bigtittes::client::feature {

enum class Category {
    combat,
    movement,
    player,
    visual,
    misc,
    overlay,
    hud,
    game,
};

[[nodiscard]] constexpr bool is_hud_module(Category category) {
    return category == Category::hud || category == Category::game;
}

inline constexpr std::array categories{
    Category::combat, Category::movement, Category::player, Category::visual, Category::misc,
};

[[nodiscard]] constexpr std::string_view category_name(Category category) {
    switch (category) {
    case Category::combat:
        return "Combat";
    case Category::movement:
        return "Movement";
    case Category::player:
        return "Player";
    case Category::visual:
        return "Visual";
    case Category::misc:
        return "Misc";
    case Category::overlay:
        return "Overlays";
    case Category::hud:
        return "HUD";
    case Category::game:
        return "Game";
    }

    return "Unknown";
}

}
