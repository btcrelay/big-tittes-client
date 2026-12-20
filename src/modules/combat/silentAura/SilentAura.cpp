#include "modules/combat/silentAura/SilentAura.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/world/View.hpp"

#include <imgui.h>

#include <array>
#include <cmath>

namespace bigtittes::client::feature::impl::combat {
namespace {

constexpr int kRingSegments = 50;
constexpr float kBoxExpand = 0.1F;

ImU32 to_u32(const setting::Color::Value& value) {
    return ImGui::ColorConvertFloat4ToU32({value[0], value[1], value[2], value[3]});
}

ImU32 transparent(ImU32 color) {
    return color & ~IM_COL32_A_MASK;
}

// a cylinder wall around the target's feet: full color at the ground, fading out at the top of its box
void ring(ImDrawList* draw, const float* feet, float radius, float height, ImU32 color) {
    std::array<ImVec2, kRingSegments + 1> bottom{};
    std::array<ImVec2, kRingSegments + 1> top{};
    std::array<bool, kRingSegments + 1> shown{};
    constexpr float kTau = 6.2831853F;
    for (int segment = 0; segment <= kRingSegments; ++segment) {
        const float angle = kTau * static_cast<float>(segment) / kRingSegments;
        const float x = feet[0] + radius * std::cos(angle);
        const float z = feet[2] + radius * std::sin(angle);
        const float low[3]{x, feet[1], z};
        const float high[3]{x, feet[1] + height, z};
        shown[segment] =
            rendering::world::project(low, bottom[segment]) && rendering::world::project(high, top[segment]);
    }
    const ImU32 faded = transparent(color);
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    for (int segment = 0; segment < kRingSegments; ++segment) {
        if (!shown[segment] || !shown[segment + 1]) {
            continue;
        }
        draw->PrimReserve(6, 4);
        const auto base = static_cast<ImDrawIdx>(draw->_VtxCurrentIdx);
        draw->PrimWriteVtx(bottom[segment], uv, color);
        draw->PrimWriteVtx(bottom[segment + 1], uv, color);
        draw->PrimWriteVtx(top[segment + 1], uv, faded);
        draw->PrimWriteVtx(top[segment], uv, faded);
        draw->PrimWriteIdx(base);
        draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1));
        draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
        draw->PrimWriteIdx(base);
        draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
        draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 3));
    }
}

}

SilentAura::SilentAura() : Base("combat.silentaura", "SilentAura", Category::combat) {
    describe("Simulates feel of Killaura\nAttacks and aims safely using built in AutoClicker to click, and Silent Aim "
             "system to aim");
    aim_speed_.describe("How fast aiming will be done silently");
    attacks_per_second_.describe("How many times per second the built in clicker attacks");
    extra_swing_distance_.describe(
        "Extra distance past attack range at which aura will begin to engage, before attacking");
    max_angle_.describe("Angle at which targets will be acquired and aimed at\n(From your cursor)");
    target_mode_.describe(
        "How Aura should prioritize targets\nArmor/Threat will default to Distance for non player targets");
    target_area_.describe(
        "Where Aura will aim towards\nCenter: Center of entity\nClosest: Closest position on entity hitbox");
    shield_check_.describe("Won't attack targets blocking with a shield\nUsing HitSwap will override this behavior");
    switch_.describe("Attacks other targets while current target is in hit cooldown");
    disable_on_death_.describe("Turns SilentAura off when you die");
    break_blocks_.describe("Prevents from aiming while attempting to break blocks");
    break_blocks_delay_.describe("Delay in milliseconds before breaking blocks");
    break_blocks_whitelist_.describe("Only counts as breaking blocks while holding one of the listed items");
    block_break_items_.describe("Items used to break blocks\nAdd items or categories: swords, axes, pickaxes, shovels, "
                                "hoes, blocks, food, potions, hand, slot1-9");
    require_mouse_down_.describe("Only aims and attacks while the attack button is held");
    show_target_.describe("Highlights the current target");
    target_color_.describe("Color of the target while not looking at it");
    attack_color_.describe("Color of the target while the silent aim is on it");
    render_type_.describe("Ring: a ring around the target's feet\nBox: a box around the target");
    movement_.describe(
        "Corrects your movement to prevent irregular speeds whilst silent aiming, which is normally impossible\n"
        "None - Does not correct your movement\nProper - Will attempt to steer you towards your cursor location with "
        "proper movements");
    limit_to_items_.describe("Aura functions only while holding selected items");
    allowed_items_.describe("Items allowed to attack with\nAdd items or categories: swords, axes, pickaxes, shovels, "
                            "hoes, blocks, food, potions, hand, slot1-9");
    break_blocks_delay_.depends_on(break_blocks_);
    break_blocks_whitelist_.depends_on(break_blocks_);
    block_break_items_.depends_on(break_blocks_whitelist_);
    break_blocks_whitelist_.set_compact_list(block_break_items_);
    target_color_.depends_on(show_target_);
    attack_color_.depends_on(show_target_);
    render_type_.depends_on(show_target_);
    allowed_items_.depends_on(limit_to_items_);
    limit_to_items_.set_compact_list(allowed_items_);
}

void SilentAura::publish(const Shown& shown) {
    std::lock_guard lock(shown_mutex_);
    shown_ = shown;
}

void SilentAura::render() {
    if (!is_enabled() || !show_target_.value() || !rendering::world::ready() || rendering::is_menu_visible()) {
        return;
    }
    std::lock_guard lock(shown_mutex_);
    if (!shown_.valid) {
        return;
    }
    float shift[3]{};
    if (!rendering::world::render_offset(shown_.identifier, shown_.position, shift)) {
        const float behind = 1.0F - rendering::world::partial_tick();
        for (int axis = 0; axis < 3; ++axis) {
            shift[axis] = -shown_.delta[axis] * behind;
        }
    }
    const ImU32 color = to_u32(shown_.looking ? attack_color_.value() : target_color_.value());
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    if (render_type_.index() == 0) {
        const float feet[3]{(shown_.low[0] + shown_.high[0]) * 0.5F + shift[0], shown_.low[1] + shift[1],
                            (shown_.low[2] + shown_.high[2]) * 0.5F + shift[2]};
        ring(draw, feet, shown_.ring_radius, shown_.high[1] - shown_.low[1], color);
        return;
    }
    float low[3]{};
    float high[3]{};
    for (int axis = 0; axis < 3; ++axis) {
        const float expand = axis == 1 ? 0.0F : kBoxExpand;
        low[axis] = shown_.low[axis] + shift[axis] - expand;
        high[axis] = shown_.high[axis] + shift[axis] + expand;
    }
    rendering::world::box_filled(draw, low, high, color);
}

const Registration<SilentAura> registration;

}
