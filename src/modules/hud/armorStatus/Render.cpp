#include "rendering/ui/hud/Elements.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/armorStatus/ArmorStatus.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/GameIcons.hpp"
#include "rendering/ui/hud/Frame.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <string>

namespace bigtittes::rendering::ui::hud {
namespace {

using Clock = std::chrono::steady_clock;
using engine::sdk::actor::HeldItem;

constexpr ImU32 kRed = IM_COL32(250, 50, 57, 255);
constexpr auto kBrokenTime = std::chrono::seconds(4);

struct Slot {
    bool low = false;
    bool broken = false;
    Clock::time_point broken_at{};
};

std::array<Slot, 4> slots;

int durability(const HeldItem& item) {
    if (item.max_damage <= 0) {
        return -1;
    }
    const int remaining = item.max_damage - item.damage;
    if (remaining == 0) {
        return 1;
    }
    if (remaining < 0) {
        return 100;
    }
    return static_cast<int>(std::ceil(static_cast<float>(remaining) / static_cast<float>(item.max_damage) * 100.0F));
}

ImU32 durability_color(float ratio) {
    const ImVec4 color = ImColor::HSV(std::clamp(ratio, 0.0F, 1.0F) / 3.0F, 0.85F, 0.95F);
    return ImGui::ColorConvertFloat4ToU32(color);
}

HeldItem preview(int slot) {
    constexpr const char* kKeys[]{"helmet", "chestplate", "leggings", "boots"};
    constexpr int kMax[]{363, 528, 495, 429};
    HeldItem item;
    item.count = 1;
    item.icon_atlas = "atlas.items";
    item.icon_key = kKeys[slot];
    item.icon_frame = 4;
    item.max_damage = kMax[slot];
    item.damage = kMax[slot] / 4;
    return item;
}

void draw_icon(const Frame& frame, const HeldItem& item, float x, float y) {
    const std::string icon = item.icon_key.empty()
        ? game_icons::resolve_block(item.name, item.aux)
        : game_icons::resolve(item.icon_atlas, item.icon_key, item.icon_frame);
    if (!icon.empty()) {
        canvas::image(frame.draw, icon, frame.at(x, y), 16.0F, 16.0F, IM_COL32_WHITE);
    }
}

void bar(const Frame& frame, float x, float y, float ratio) {
    rect(frame, x, y, 20.0F, 1.5F, IM_COL32(0, 0, 0, 153), 1.0F);
    if (ratio > 0.0F) {
        rect(frame, x, y, 20.0F * ratio, 1.5F, durability_color(ratio), 1.0F);
    }
}

void warning(const Frame& frame, float y, float width, float height, int percent) {
    const float ratio = static_cast<float>(percent) / 100.0F;
    if (ratio < 0.1F) {
        const float strength = (0.1F - ratio) / 0.1F;
        rect(frame, 0.0F, y, width, height, IM_COL32(250, 50, 57, static_cast<int>(30.0F + 30.0F * strength)));
    }
}

void draw_detailed(const Frame& frame, const HeldItem& item, bool broken, float y, float width, float height) {
    if (broken) {
        rect(frame, 0.0F, y, width, height, IM_COL32(250, 50, 57, 120));
        image(frame, "armor", 4.0F, y + 3.0F, 10.8F, 10.8F, kRed);
        image(frame, "bar-1", 28.0F, y + 13.0F, 3.0F, 3.0F, kRed);
        rect(frame, 22.0F, y + 4.0F, 2.0F, 12.0F, kRed);
        hud::text(frame, 0.85F, 28.0F, y + 5.0F - 2.0F, IM_COL32_WHITE, "0%");
        return;
    }
    const int percent = durability(item);
    warning(frame, y, width, height, std::max(percent, 0));
    rect(frame, 22.0F, y + 4.0F, 2.0F, 12.0F, IM_COL32(255, 255, 255, 51));
    draw_icon(frame, item, 4.0F, y + 2.0F);
    if (percent == -1) {
        return;
    }
    hud::text(frame, 0.85F, 28.0F, y + 5.0F - 2.0F, IM_COL32_WHITE, std::to_string(percent) + "%");
    bar(frame, 28.0F, y + 13.0F, static_cast<float>(percent) / 100.0F);
}

void draw_compact(const Frame& frame, const HeldItem& item, bool broken, bool last, float y, float width,
                  float height) {
    if (broken) {
        rect(frame, 0.0F, y, width, height, IM_COL32(250, 50, 57, 120));
        image(frame, "armor", 6.0F, y + 3.0F, 10.8F, 10.8F, kRed);
        return;
    }
    const int percent = durability(item);
    if (percent == -1) {
        draw_icon(frame, item, 5.0F, y);
        return;
    }
    warning(frame, y, width, height, percent);
    draw_icon(frame, item, 5.0F, y);
    bar(frame, 3.0F, y + 17.0F, static_cast<float>(percent) / 100.0F);
    if (!last) {
        rect(frame, 9.0F, y + 23.0F, 8.0F, 2.0F, IM_COL32(255, 255, 255, 51));
    }
}

}

void render_armor_status() {
    auto* self = client::feature::Manager::instance().find<client::feature::impl::overlay::ArmorStatus>();
    if (self == nullptr || !self->is_enabled()) {
        return;
    }
    const auto status = engine::sdk::actor::local_status();
    const auto now = Clock::now();
    std::array<HeldItem, 4> items = status.armor;
    bool any = false;
    for (const auto& item : items) {
        any = any || item.count > 0;
    }
    const bool previewing = !any && editing();
    std::array<bool, 4> shown{};
    for (int index = 0; index < 4; ++index) {
        auto& slot = slots[static_cast<std::size_t>(index)];
        auto& item = items[static_cast<std::size_t>(index)];
        if (previewing) {
            item = preview(index);
        }
        if (item.count > 0) {
            slot.broken = false;
            slot.low = durability(item) != -1 && durability(item) <= 2;
        } else if (slot.low) {
            slot.broken = true;
            slot.low = false;
            slot.broken_at = now;
        }
        if (slot.broken && now - slot.broken_at > kBrokenTime) {
            slot.broken = false;
        }
        shown[static_cast<std::size_t>(index)] = item.count > 0 || slot.broken;
    }

    const bool compact = self->compact();
    const float item_height = compact ? 22.0F : 20.0F;
    const float step = item_height + (compact ? 2.0F : 0.0F);
    const float width = compact ? 26.0F : 54.0F;
    int visible = 0;
    for (const bool value : shown) {
        visible += value ? 1 : 0;
    }
    float height = visible == 0 ? 0.0F : static_cast<float>(visible) * step + 4.0F - (compact ? 2.0F : 0.0F);
    const Frame frame = begin(*self, width, height, {4.0F, 360.0F}, self->background());
    float y = 2.0F;
    int drawn = 0;
    for (int index = 0; index < 4; ++index) {
        if (!shown[static_cast<std::size_t>(index)]) {
            continue;
        }
        ++drawn;
        const auto& item = items[static_cast<std::size_t>(index)];
        const bool broken = slots[static_cast<std::size_t>(index)].broken;
        if (compact) {
            draw_compact(frame, item, broken, drawn == visible, y, width, item_height);
        } else {
            draw_detailed(frame, item, broken, y, width, item_height);
        }
        y += step;
    }
}

}
