#include "rendering/ui/ArrayList.hpp"

#include "modules/Manager.hpp"
#include "modules/visual/arrayList/ArrayList.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/Theme.hpp"
#include "rendering/ui/ClickGui.hpp"
#include "rendering/Overlay.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace bigtittes::rendering::ui::array_list {
namespace {

using namespace canvas;
using client::feature::Base;
using Clock = std::chrono::steady_clock;

constexpr float kStep = 0.08F;

// 26.52 port of each module's own list color (rgb), the "Module color" mode; anything missing draws white
constexpr std::pair<std::string_view, ImU32> kModuleColors[]{
    {"combat.aimassist", 0xFB0006},    {"combat.triggerbot", 0xFF0B11}, {"combat.autoclicker", 0xFF0B11},
    {"combat.rightclicker", 0xFF0B11}, {"combat.jumpreset", 0x328FA8},  {"combat.velocity", 0xFF0084},
    {"combat.killaura", 0xDB1136},     {"combat.sprint", 0x00FF8C},     {"combat.wtap", 0xF5CE42},
    {"combat.reach", 0x00FF00},        {"movement.safewalk", 0x73FA3D}, {"movement.scaffold", 0x00C1DE},
    {"movement.speed", 0x00C1DE},      {"misc.xray", 0x00FFFF},         {"misc.fastplace", 0x05FF20},
    {"misc.autotool", 0x62F442},       {"player.autoarmor", 0x42CBF4},  {"misc.cheststeal", 0xFFFF30},
    {"misc.antibot", 0xFF9100},        {"visual.fullbright", 0xFFFF00}, {"visual.storageesp", 0x34DF32},
};

ImU32 module_color(const Base& feature) {
    for (const auto& [id, rgb] : kModuleColors) {
        if (id == feature.id()) {
            return theme::rgb(static_cast<int>((rgb >> 16) & 0xFF), static_cast<int>((rgb >> 8) & 0xFF),
                              static_cast<int>(rgb & 0xFF));
        }
    }
    return theme::white;
}

// modules turned off from the list itself stay listed, greyed, until the menu closes
std::vector<const Base*> clicked_off;
constexpr auto kStepInterval = std::chrono::milliseconds(10);

struct Row {
    float progress = 0.0F;
    bool shown = false;
};

std::unordered_map<const Base*, Row> rows;
Clock::time_point last_step;

void animate(const client::feature::impl::visual::ArrayList& self) {
    const auto now = Clock::now();
    const auto steps =
        last_step.time_since_epoch().count() == 0 ? 1 : static_cast<int>((now - last_step) / kStepInterval);
    if (steps > 0) {
        last_step = now;
    }
    for (auto& [feature, row] : rows) {
        const float target = row.shown ? 1.0F : 0.0F;
        if (!self.animations()) {
            row.progress = target;
        } else if (row.progress < target) {
            row.progress = std::min(target, row.progress + kStep * static_cast<float>(steps));
        } else {
            row.progress = std::max(target, row.progress - kStep * static_cast<float>(steps));
        }
    }
}

// a leading section sign + 'c' marks a red suffix, the way AutoArmor flags combat
constexpr std::string_view kRedCode = "\xC2\xA7"
                                      "c";

std::string_view suffix_text(std::string_view suffix) {
    return suffix.starts_with(kRedCode.substr(0, 2)) && suffix.size() >= kRedCode.size()
        ? suffix.substr(kRedCode.size())
        : suffix;
}

ImU32 suffix_color(std::string_view suffix) {
    return suffix.starts_with(kRedCode) ? theme::rgb(255, 85, 85) : theme::rgb(150, 150, 150);
}

}

void render() {
    auto* self = client::feature::Manager::instance().find<client::feature::impl::visual::ArrayList>();
    if (self == nullptr || !self->is_enabled()) {
        rows.clear();
        return;
    }

    fit_to_display();
    theme::sync();
    const float scale = self->scale();
    const float text_scale = scale;

    const bool menu_open = rendering::is_menu_visible();
    if (!menu_open || !self->click_disable()) {
        clicked_off.clear();
    }
    const auto is_clicked_off = [](const Base* feature) {
        return std::find(clicked_off.begin(), clicked_off.end(), feature) != clicked_off.end();
    };
    for (const auto& feature : client::feature::Manager::instance().features()) {
        const auto category = feature->category();
        if (category != client::feature::Category::overlay && !client::feature::is_hud_module(category)) {
            rows[feature.get()].shown =
                (feature->is_enabled() || is_clicked_off(feature.get())) && !self->hidden(feature->name());
        }
    }
    animate(*self);

    std::vector<const Base*> listed;
    for (const auto& [feature, row] : rows) {
        if (row.progress > 0.0F) {
            listed.push_back(feature);
        }
    }
    std::unordered_map<const Base*, std::string> suffixes;
    for (const Base* feature : listed) {
        suffixes[feature] = is_clicked_off(feature) ? std::string("\xC2\xA7"
                                                                  "7| Disabled")
                                                    : self->suffix_of(*feature);
    }
    const auto suffix_width = [&](const Base* feature) {
        const std::string& suffix = suffixes[feature];
        return suffix.empty() ? 0.0F : text_width(Font::regular, text_scale, " " + std::string(suffix_text(suffix)));
    };
    const auto row_width = [&](const Base* feature) {
        return text_width(Font::regular, text_scale, feature->name()) + suffix_width(feature) + u(7.0F * scale);
    };
    if (self->sort_alphabetically()) {
        std::sort(listed.begin(), listed.end(), [](const Base* a, const Base* b) {
            return a->name() < b->name();
        });
    } else {
        std::sort(listed.begin(), listed.end(), [&](const Base* a, const Base* b) {
            return row_width(a) > row_width(b);
        });
    }

    const float watermark_height = 9.0F * scale;
    const float badge_h = watermark_height * 0.78F;
    const float watermark_width = self->watermark()
        ? image_size("bigtittes_word", watermark_height * 720.0F / 101.0F, watermark_height).x +
            u(watermark_height * 0.35F) + image_size("bigtittes_badge", badge_h * 120.0F / 69.0F, badge_h).x
        : 0.0F;
    // whole pixels so stacked rows share an edge instead of overlapping on a blended seam
    const float row_height = std::round(font_size(text_scale) + u(3.0F * scale));
    float widest = watermark_width;
    for (const Base* feature : listed) {
        widest = std::max(widest, row_width(feature));
    }
    const float header = self->watermark() ? u(15.0F * scale) : 0.0F;
    const float display_width = ImGui::GetIO().DisplaySize.x;
    const ImVec4 column = overlay_frame_rect(*self);
    float frame_left = display_width - u(4.0F) - widest;
    float frame_right = display_width - u(4.0F);
    float top = u(4.0F);
    bool right_anchored = true;
    if (column.x != 0.0F || column.y != 0.0F) {
        right_anchored = column.x + column.z * 0.5F >= display_width * 0.5F;
        frame_left = right_anchored ? column.x + column.z - widest : column.x;
        frame_right = frame_left + widest;
        top = column.w > 0.0F ? column.y + column.w + u(4.0F) : column.y;
    }

    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    float y = std::round(top);

    if (self->watermark()) {
        logo(draw, {right_anchored ? frame_right - watermark_width : frame_left, y}, watermark_height);
        y += header;
    }
    if (const std::string custom = self->custom_text(); !custom.empty()) {
        const float custom_scale = 22.0F / 16.0F * text_scale;
        ImU32 custom_color = theme::accent().start;
        if (self->custom_text_colored()) {
            const auto& value = self->custom_text_color();
            custom_color = ImGui::ColorConvertFloat4ToU32({value[0], value[1], value[2], value[3]});
        }
        const float custom_width = text_width(Font::regular, custom_scale, custom);
        const float custom_x =
            right_anchored ? frame_right - custom_width - u(2.0F * scale) : frame_left + u(2.0F * scale);
        if (self->shadow()) {
            text(draw, Font::regular, custom_scale, {custom_x + u(1.0F * scale), y + u(1.0F * scale)},
                 theme::rgb(0, 0, 0, 170), custom);
        }
        text(draw, Font::regular, custom_scale, {custom_x, y}, custom_color, custom);
        y += font_size(custom_scale) + u(4.0F * scale);
    }
    if (listed.empty()) {
        return;
    }

    // the reference only rounds this list with its smooth font, which is never offered for 26.x (no version
    // constraint registered), so the radius is always 0 and every corner is square
    const float radius = 0.0F;
    const float bar = u(1.5F * scale);
    const ImU32 background = theme::rgb(20, 20, 20, 160);
    const ImU32 shadow = theme::rgb(0, 0, 0, self->background() ? 80 : 170);
    const auto& custom = self->color();
    const ImU32 custom_color = ImGui::ColorConvertFloat4ToU32({custom[0], custom[1], custom[2], custom[3]});
    y = std::round(y + u(1.0F * scale));
    const float list_top = y;
    const float list_bottom = y + row_height * static_cast<float>(listed.size());
    using ColorMode = client::feature::impl::visual::ArrayList::ColorMode;
    const bool gradient = self->color_mode() == ColorMode::gui && theme::accent().gradient;
    const auto shade = [&](int start) {
        if (gradient) {
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, start, draw->VtxBuffer.Size, {0.0F, list_top},
                                                          {0.0F, list_bottom}, theme::accent().start,
                                                          theme::accent().end);
        }
    };
    const ImDrawFlags outer_top = right_anchored ? ImDrawFlags_RoundCornersTopLeft : ImDrawFlags_RoundCornersTopRight;
    const ImDrawFlags outer_bottom =
        right_anchored ? ImDrawFlags_RoundCornersBottomLeft : ImDrawFlags_RoundCornersBottomRight;
    const ImDrawFlags edge_top = right_anchored ? ImDrawFlags_RoundCornersTopRight : ImDrawFlags_RoundCornersTopLeft;
    const ImDrawFlags edge_bottom =
        right_anchored ? ImDrawFlags_RoundCornersBottomRight : ImDrawFlags_RoundCornersBottomLeft;

    // a row that is only a hair wider than the next takes its width, and one that is wider by less than a corner
    // radius gets pushed out to a full radius, so every step in the outline has room for its rounded corner
    std::vector<float> widths(listed.size());
    for (std::size_t index = 0; index < listed.size(); ++index) {
        widths[index] = row_width(listed[index]);
    }
    for (std::size_t index = 0; index + 1 < listed.size(); ++index) {
        const float next = widths[index + 1];
        const float step = widths[index] - next;
        if (std::abs(step) < radius) {
            widths[index] = next;
        }
        if (next < widths[index] && step < radius) {
            widths[index] += radius - step;
        }
    }

    for (std::size_t index = 0; index < listed.size(); ++index) {
        const Base* feature = listed[index];
        const float width = widths[index];
        const float progress = rows[feature].progress;
        const bool disabled = is_clicked_off(feature);
        ImU32 solid = self->color_mode() == ColorMode::custom ? custom_color
            : self->color_mode() == ColorMode::module         ? module_color(*feature)
                                                              : theme::accent().start;
        if (disabled) {
            solid = theme::rgb(20, 20, 20, 100);
        }
        const bool first = index == 0;
        const bool last = index + 1 == listed.size();
        const float previous = first ? 0.0F : widths[index - 1];
        const float next = last ? 0.0F : widths[index + 1];

        const float slide = width * (1.0F - progress);
        const float x = std::round(right_anchored ? frame_right - width + slide : frame_left - slide);
        const ImVec2 min(x, y);
        const ImVec2 max(x + width, y + row_height);

        ImDrawFlags corners = 0;
        if (first || previous < width) {
            corners |= outer_top;
        }
        if (last || next < width) {
            corners |= outer_bottom;
        }
        if (first) {
            corners |= edge_top;
        }
        if (last) {
            corners |= edge_bottom;
        }
        if (corners == 0) {
            corners = ImDrawFlags_RoundCornersNone;
        }

        if (menu_open && self->click_disable() && ImGui::IsMouseHoveringRect(min, max)) {
            solid = theme::lerp(solid, theme::white, 0.2F);
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                auto* target = const_cast<Base*>(feature);
                if (disabled) {
                    clicked_off.erase(std::find(clicked_off.begin(), clicked_off.end(), feature));
                } else {
                    clicked_off.push_back(feature);
                }
                toggle_module(*target);
            }
        }
        if (self->background()) {
            // no antialiased fringe: it would double up where two rows meet and split the column into strips
            const ImDrawListFlags flags = draw->Flags;
            draw->Flags &= ~ImDrawListFlags_AntiAliasedFill;
            draw->AddRectFilled(min, max, background, radius, corners);
            draw->Flags = flags;
        }
        ImDrawFlags bar_corners = ImDrawFlags_RoundCornersNone;
        if (first) {
            bar_corners = edge_top;
        }
        if (last) {
            bar_corners = first ? (edge_top | edge_bottom) : edge_bottom;
        }
        const int bar_start = draw->VtxBuffer.Size;
        if (right_anchored) {
            draw->AddRectFilled({max.x - bar, min.y}, max, solid, radius, bar_corners);
        } else {
            draw->AddRectFilled(min, {min.x + bar, max.y}, solid, radius, bar_corners);
        }
        if (!disabled) {
            shade(bar_start);
        }

        const float text_x = right_anchored ? min.x + u(3.5F * scale) : min.x + bar + u(2.0F * scale);
        const float mid = (min.y + max.y) * 0.5F;
        if (self->shadow()) {
            text_mid(draw, Font::regular, text_scale, text_x + u(1.0F * scale), mid + u(1.0F * scale), shadow,
                     feature->name());
        }
        const int text_start = draw->VtxBuffer.Size;
        text_mid(draw, Font::regular, text_scale, text_x, mid, disabled ? theme::rgb(150, 150, 150) : solid,
                 feature->name());
        if (!disabled) {
            shade(text_start);
        }
        if (const std::string& suffix = suffixes[feature]; !suffix.empty()) {
            const std::string shown = " " + std::string(suffix_text(suffix));
            const float suffix_x = text_x + text_width(Font::regular, text_scale, feature->name());
            if (self->shadow()) {
                text_mid(draw, Font::regular, text_scale, suffix_x + u(1.0F * scale), mid + u(1.0F * scale), shadow,
                         shown);
            }
            text_mid(draw, Font::regular, text_scale, suffix_x, mid, suffix_color(suffix), shown);
        }
        y += row_height;
    }
}

}
