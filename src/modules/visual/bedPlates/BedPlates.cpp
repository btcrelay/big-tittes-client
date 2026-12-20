#include "modules/visual/bedPlates/BedPlates.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/FormattedText.hpp"
#include "rendering/ui/GameIcons.hpp"
#include "rendering/world/View.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace bigtittes::client::feature::impl::visual {
namespace {

namespace canvas = rendering::ui::canvas;

constexpr float kIcon = 16.0F;
constexpr float kIconStep = 18.0F;
constexpr float kPanelHeight = 22.0F;
constexpr float kDistanceHeight = 8.0F;
constexpr float kTextScale = 0.9F;
constexpr auto kStale = std::chrono::milliseconds(1000);

}

BedPlates::BedPlates() : Base("visual.bedplates", "BedPlates", Category::visual) {
    describe("Shows block types around beds");
    show_distance_.describe("Shows how far the bed is above its plate");
}

void BedPlates::publish(std::vector<Plate> plates, const float* eye) {
    std::lock_guard lock(mutex_);
    plates_ = std::move(plates);
    std::copy(eye, eye + 3, eye_);
    published_at_ = std::chrono::steady_clock::now();
}

// a plate floats on top of each bed: the block icons in a row, the distance above them; it keeps the same size on
// screen at any distance, like the reference scaling it with the distance
void BedPlates::render() {
    if (!is_enabled() || !rendering::world::ready() || !rendering::is_game_cursor_locked()) {
        return;
    }
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const float k = canvas::u(1.0F);
    std::lock_guard lock(mutex_);
    if (std::chrono::steady_clock::now() - published_at_ > kStale) {
        return;
    }
    for (const Plate& plate : plates_) {
        const float anchor[3]{static_cast<float>(plate.x) + 0.5F, static_cast<float>(plate.y) + 1.0F,
                              static_cast<float>(plate.z) + 0.5F};
        ImVec2 screen{};
        if (!rendering::world::project(anchor, screen)) {
            continue;
        }
        std::vector<std::string> icons;
        for (const std::string& block : plate.blocks) {
            if (std::string icon = rendering::ui::game_icons::resolve_block(block, 0); !icon.empty()) {
                icons.push_back(std::move(icon));
            }
        }
        const float distance =
            std::sqrt((anchor[0] - eye_[0]) * (anchor[0] - eye_[0]) + (anchor[1] - eye_[1]) * (anchor[1] - eye_[1]) +
                      (anchor[2] - eye_[2]) * (anchor[2] - eye_[2]));
        const std::string label = std::to_string(static_cast<int>(distance)) + "m";
        const bool show_distance = show_distance_.value();
        float width = static_cast<float>(std::max<std::size_t>(icons.size(), 1)) * kIconStep + 6.0F;
        float height = kPanelHeight;
        if (show_distance) {
            width = std::max(rendering::ui::formatted::game_width(k * kTextScale, label) / k + 10.0F, width);
            height += kDistanceHeight;
        }
        const ImVec2 min{screen.x - width * 0.5F * k, screen.y - height * k};
        const ImVec2 max{screen.x + width * 0.5F * k, screen.y};
        draw->AddRectFilled({min.x, min.y - k}, max, IM_COL32(0, 0, 0, 150), 6.0F * k);
        draw->AddRect({min.x, min.y - k}, max, IM_COL32(45, 45, 45, 255), 6.0F * k, 0, k);
        float icon_x = min.x + 4.0F * k;
        const float icon_y = max.y - 20.0F * k;
        for (const std::string& icon : icons) {
            canvas::image(draw, icon, {icon_x, icon_y}, kIcon * k / canvas::unit(), kIcon * k / canvas::unit(),
                          IM_COL32_WHITE);
            icon_x += kIconStep * k;
        }
        if (show_distance) {
            const float text_width = rendering::ui::formatted::game_width(k * kTextScale, label);
            rendering::ui::formatted::game_draw(draw, k * kTextScale, {screen.x - text_width * 0.5F, min.y + 2.0F * k},
                                                IM_COL32_WHITE, label);
        }
    }
}

const Registration<BedPlates> registration;

}
