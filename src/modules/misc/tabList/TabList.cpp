#include "modules/misc/tabList/TabList.hpp"

#include "modules/Manager.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/JavaFont.hpp"
#include "rendering/ui/JavaTabListData.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace bigtittes::client::feature::impl::misc {
namespace {

// java 1.8.9 GuiPlayerTabOverlay, in gui pixels
constexpr int kMaxPlayers = 80;
constexpr int kMaxRows = 20;
constexpr int kColumnGap = 5;
constexpr int kRowHeight = 9;
constexpr int kTop = 10;
constexpr ImU32 kBackground = IM_COL32(0, 0, 0, 128);
constexpr ImU32 kSlot = IM_COL32(255, 255, 255, 32);

int text_width(const std::string& text) {
    return static_cast<int>(std::lround(rendering::ui::java_font::width(1.0F, text)));
}

void player_face(ImDrawList* draw, float k, float x, float y, const engine::sdk::world::PlayerEntry& player) {
    for (int row = 0; row < 8; ++row) {
        for (int column = 0; column < 8; ++column) {
            const std::size_t index = static_cast<std::size_t>(row * 8 + column);
            const ImU32 color = player.has_face
                ? IM_COL32(player.face_rgba[index * 4], player.face_rgba[index * 4 + 1],
                           player.face_rgba[index * 4 + 2], player.face_rgba[index * 4 + 3])
                : static_cast<ImU32>(rendering::ui::java_tablist_data::steve_face[index]);
            if ((color & IM_COL32_A_MASK) == 0) {
                continue;
            }
            const float left = x + static_cast<float>(column) * k;
            const float top = y + static_cast<float>(row) * k;
            draw->AddRectFilled({left, top}, {left + k, top + k}, color);
        }
    }
}

// Bedrock doesn't expose latency in this player list, so show Java's full-signal sprite.
void ping_icon(ImDrawList* draw, float k, float x, float y) {
    constexpr int kFullSignal = 0;
    for (int row = 0; row < 8; ++row) {
        for (int column = 0; column < 10; ++column) {
            const std::size_t index = static_cast<std::size_t>(kFullSignal * 80 + row * 10 + column);
            const ImU32 color = static_cast<ImU32>(rendering::ui::java_tablist_data::ping_sprites[index]);
            if ((color & IM_COL32_A_MASK) == 0) {
                continue;
            }
            const float left = x + static_cast<float>(column) * k;
            const float top = y + static_cast<float>(row) * k;
            draw->AddRectFilled({left, top}, {left + k, top + k}, color);
        }
    }
}

}

TabList::TabList() : Base("misc.tablist", "TabList", Category::misc) {
    describe("Shows the java player list while you hold Tab");
}

void TabList::publish(std::vector<engine::sdk::world::PlayerEntry> players) {
    std::lock_guard lock(mutex_);
    players_ = std::move(players);
}

void TabList::on_disable() {
    publish({});
}

void TabList::render() {
    if (!is_enabled() || !platform::input::held(platform::input::Action::tab) || !rendering::is_game_cursor_locked() ||
        rendering::is_hud_hidden()) {
        return;
    }
    std::lock_guard lock(mutex_);
    if (players_.empty()) {
        return;
    }
    const int players = std::min(static_cast<int>(players_.size()), kMaxPlayers);
    int name_width = 0;
    for (int index = 0; index < players; ++index) {
        name_width = std::max(name_width, text_width(players_[index].name));
    }
    int rows = players;
    int columns = 1;
    while (rows > kMaxRows) {
        ++columns;
        rows = (players + columns - 1) / columns;
    }
    const float k = rendering::ui::canvas::u(1.0F);
    const int width = static_cast<int>(ImGui::GetIO().DisplaySize.x / k);
    const int slot_width = std::min(columns * (name_width + 9 + 13), width - 50) / columns;
    const int left = width / 2 - (slot_width * columns + (columns - 1) * kColumnGap) / 2;
    const int total = slot_width * columns + (columns - 1) * kColumnGap;

    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const auto rect = [&](int x0, int y0, int x1, int y1, ImU32 color) {
        draw->AddRectFilled({static_cast<float>(x0) * k, static_cast<float>(y0) * k},
                            {static_cast<float>(x1) * k, static_cast<float>(y1) * k}, color);
    };
    rect(width / 2 - total / 2 - 1, kTop - 1, width / 2 + total / 2 + 1, kTop + rows * kRowHeight, kBackground);
    for (int index = 0; index < players; ++index) {
        const int column = index / rows;
        const int row = index % rows;
        const int x = left + column * slot_width + column * kColumnGap;
        const int y = kTop + row * kRowHeight;
        rect(x, y, x + slot_width, y + 8, kSlot);
        player_face(draw, k, static_cast<float>(x + 1) * k, static_cast<float>(y) * k, players_[index]);
        rendering::ui::java_font::draw(draw, k, {static_cast<float>(x + 10) * k, static_cast<float>(y) * k},
                                       IM_COL32_WHITE, players_[index].name, true);
        ping_icon(draw, k, static_cast<float>(x + slot_width - 11) * k, static_cast<float>(y) * k);
    }
}

const Registration<TabList> registration;

}
