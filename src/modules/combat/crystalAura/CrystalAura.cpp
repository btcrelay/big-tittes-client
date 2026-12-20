#include "modules/combat/crystalAura/CrystalAura.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/FormattedText.hpp"
#include "rendering/world/View.hpp"

#include <cmath>

namespace bigtittes::client::feature::impl::combat {
namespace {

constexpr int kCylinderSegments = 50;
constexpr float kTwoPi = 6.28318530718F;

ImU32 to_color(const setting::Color::Value& value) {
    return ImGui::ColorConvertFloat4ToU32({value[0], value[1], value[2], value[3]});
}

// GuiRenderPrimitives' target cylinder: the sides of an open cylinder, full colour at the feet fading out at the top
void cylinder(ImDrawList* draw, const float* feet, float radius, float height, ImU32 color) {
    const ImU32 clear = color & ~IM_COL32_A_MASK;
    for (int segment = 0; segment < kCylinderSegments; ++segment) {
        const float first = kTwoPi * static_cast<float>(segment) / kCylinderSegments;
        const float second = kTwoPi * static_cast<float>(segment + 1) / kCylinderSegments;
        const float points[4][3]{
            {feet[0] + radius * std::cos(first), feet[1], feet[2] + radius * std::sin(first)},
            {feet[0] + radius * std::cos(second), feet[1], feet[2] + radius * std::sin(second)},
            {feet[0] + radius * std::cos(second), feet[1] + height, feet[2] + radius * std::sin(second)},
            {feet[0] + radius * std::cos(first), feet[1] + height, feet[2] + radius * std::sin(first)},
        };
        ImVec2 screen[4];
        bool visible = true;
        for (int corner = 0; corner < 4 && visible; ++corner) {
            visible = rendering::world::project(points[corner], screen[corner]);
        }
        if (!visible) {
            continue;
        }
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        draw->PrimReserve(6, 4);
        const auto base = static_cast<ImDrawIdx>(draw->_VtxCurrentIdx);
        draw->PrimWriteVtx(screen[0], uv, color);
        draw->PrimWriteVtx(screen[1], uv, color);
        draw->PrimWriteVtx(screen[2], uv, clear);
        draw->PrimWriteVtx(screen[3], uv, clear);
        draw->PrimWriteIdx(base);
        draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1));
        draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
        draw->PrimWriteIdx(base);
        draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
        draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 3));
    }
}

}

CrystalAura::CrystalAura() : Base("combat.crystalaura", "CrystalAura", Category::combat) {
    describe("Automatically places crystals on obsidian and breaks them for you.");
    mode_.describe("Auto - Automatically finds targets and places/breaks crystals\nManual - Hold right-click on obsidian with crystal to place and break crystals");
    const std::vector<int> automatic{0};
    const std::vector<int> by_hand{1};
    for (setting::Boolean* value : target_filter_.kinds()) {
        value->depends_on(mode_, automatic);
    }
    for (setting::Boolean* value : target_filter_.ignores()) {
        value->depends_on(mode_, automatic);
    }
    target_mode_.describe("How targets will be prioritized\nArmor will default to Distance for non player targets");
    range_.describe("Range to check for targets");
    max_angle_.describe("Angle at which targets will be acquired and aimed at\n(From your cursor)");
    aim_.describe("Turns toward the current crystal or its placement face.");
    aim_accuracy_.describe("Higher values aim closer to the nearest visible interaction point.");
    aim_accuracy_.depends_on(aim_);
    aim_speed_.describe("Aim rotation speed");
    silent_aim_.describe("Only the server sees the aim, your camera stays where it is");
    min_efficiency_.describe("Minimum damage efficiency (0-100%) for placing and breaking crystals");
    delay_.describe("Delay before activating");
    max_self_damage_.describe("Maximum self damage allowed");
    blatant_.describe("Places obsidian and crystals straight from the hotbar without switching to them, you keep your item in hand");
    auto_obsidian_.describe("Automatically places obsidian to place crystals");
    anti_suicide_.describe("Prevents placing/breaking if it will result in fatal damage");
    optimization_.describe("Controls crystal optimization behavior\nNone - No crystal optimization\nRapid fire - Crystals are broken and replaced in same tick when possible\nPredict - Predicts explosion timing and pre-removes crystal for faster placement(potentially unsafe)");
    rapid_min_efficiency_.describe("Minimum damage efficiency (0-100%) to trigger rapid fire when placing/breaking crystals");
    predict_attack_velocity_.describe("Predicts target movement when calculating damage after successfully attacking");
    center_screen_.describe("Renders crystal info on the center of your screen");
    show_target_.describe("Draws a ring around the current target");
    target_color_.describe("Ring colour while placing");
    attack_color_.describe("Ring colour while breaking");
    for (setting::Base* value : std::initializer_list<setting::Base*>{&target_mode_, &range_, &max_angle_, &aim_speed_,
             &silent_aim_, &min_efficiency_, &blatant_, &delay_, &max_self_damage_, &auto_obsidian_, &anti_suicide_, &optimization_,
             &predict_attack_velocity_, &center_screen_, &show_target_}) {
        value->depends_on(mode_, automatic);
    }
    rapid_min_efficiency_.depends_on(optimization_, {0});
    target_color_.depends_on(show_target_);
    attack_color_.depends_on(show_target_);

    manual_aim_speed_.describe("Aim rotation speed");
    manual_silent_aim_.describe("Only the server sees the aim, your camera stays where it is");
    manual_anti_suicide_.describe("Prevents breaking if it will result in fatal damage");
    manual_max_self_damage_.describe("Maximum self damage allowed");
    manual_delay_.describe("Delay between break/place cycles");
    manual_optimization_.describe("Controls crystal optimization behavior\nNone - No crystal optimization\nRapid fire - Crystals are broken and replaced in same tick when possible\nPredict - Predicts explosion timing and pre-removes crystal for faster placement(potentially unsafe)");
    place_obsidian_.describe("Automatically places obsidian from hotbar when hovering a valid placement surface");
    show_target_block_.describe("Renders a highlight on the target obsidian block");
    for (setting::Base* value : std::initializer_list<setting::Base*>{&manual_aim_speed_, &manual_silent_aim_, &manual_anti_suicide_,
             &manual_max_self_damage_, &manual_delay_, &manual_optimization_, &place_obsidian_, &show_target_block_}) {
        value->depends_on(mode_, by_hand);
    }
}

std::string CrystalAura::detailed_suffix() const {
    std::lock_guard lock(mutex_);
    return suffix_;
}

void CrystalAura::publish(Shown shown, std::string suffix) {
    std::lock_guard lock(mutex_);
    shown_ = std::move(shown);
    suffix_ = std::move(suffix);
}

void CrystalAura::on_disable() {
    publish({}, {});
}

// ModuleDisplayInfo: the hotbar crystal count in its stock colour, the module tag after it
void CrystalAura::render_center(ImDrawList* draw, const Shown& shown) const {
    const ImU32 count_color = shown.crystal_count >= 32 ? IM_COL32(2, 190, 58, 255)
                              : shown.crystal_count >= 16 ? IM_COL32(255, 249, 18, 255)
                                                          : IM_COL32(255, 20, 20, 255);
    std::string count = (shown.acting ? "§5§l" : "§r") + std::to_string(shown.crystal_count);
    if (shown.show_status) {
        count += " §c[" + shown.status + "]";
    }
    const std::string suffix = std::string(" ") + (shown.acting ? "§f§l" : "§7") + "(CrystalAura)";
    namespace formatted = rendering::ui::formatted;
    const float pixel = rendering::ui::canvas::u(1.0F);
    const float width = formatted::game_width(pixel, count + suffix);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float x = display.x * 0.5F - std::ceil(width * 0.5F);
    const float y = display.y * 0.5F + rendering::ui::canvas::u(10.0F);
    formatted::game_draw(draw, pixel, {x, y}, count_color, count, true);
    formatted::game_draw(draw, pixel, {x + formatted::game_width(pixel, count), y}, count_color, suffix, true);
}

void CrystalAura::render() {
    if (!is_enabled() || !rendering::world::ready()) {
        return;
    }
    std::lock_guard lock(mutex_);
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    if (shown_.block && (!manual() || show_target_block())) {
        const float low[3]{static_cast<float>((*shown_.block)[0]), static_cast<float>((*shown_.block)[1]),
                           static_cast<float>((*shown_.block)[2])};
        const float high[3]{low[0] + 1.0F, low[1] + 1.0F, low[2] + 1.0F};
        rendering::world::box_filled(draw, low, high, shown_.block_color);
    }
    if (manual()) {
        return;
    }
    if (show_target() && shown_.has_target && rendering::is_game_cursor_locked()) {
        float feet[3]{shown_.target_feet[0], shown_.target_feet[1], shown_.target_feet[2]};
        float offset[3]{};
        if (rendering::world::render_offset(shown_.target_identifier, feet, offset)) {
            for (int axis = 0; axis < 3; ++axis) {
                feet[axis] += offset[axis];
            }
        }
        cylinder(draw, feet, shown_.target_radius, shown_.target_height,
                 to_color(shown_.attacking ? attack_color_.value() : target_color_.value()));
    }
    if (center_screen() && rendering::is_game_cursor_locked() && !rendering::is_menu_visible()) {
        render_center(ImGui::GetForegroundDrawList(), shown_);
    }
}

const Registration<CrystalAura> registration;

}
