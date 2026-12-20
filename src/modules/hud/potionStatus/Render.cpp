#include "rendering/ui/hud/Elements.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/potionStatus/PotionStatus.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/GameIcons.hpp"
#include "rendering/ui/Theme.hpp"
#include "rendering/ui/hud/Frame.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace bigtittes::rendering::ui::hud {
namespace {

using engine::sdk::actor::ActiveEffect;
using engine::sdk::actor::Effect;

constexpr float kPi = 3.14159265F;
constexpr float kRow = 30.0F;

constexpr const char* kNames[]{"",
                               "Speed",
                               "Slowness",
                               "Haste",
                               "Mining Fatigue",
                               "Strength",
                               "Instant Health",
                               "Instant Damage",
                               "Jump Boost",
                               "Nausea",
                               "Regeneration",
                               "Resistance",
                               "Fire Resistance",
                               "Water Breathing",
                               "Invisibility",
                               "Blindness",
                               "Night Vision",
                               "Hunger",
                               "Weakness",
                               "Poison",
                               "Wither",
                               "Health Boost",
                               "Absorption",
                               "Saturation",
                               "Levitation",
                               "Fatal Poison",
                               "Conduit Power",
                               "Slow Falling",
                               "Bad Omen",
                               "Hero of the Village",
                               "Darkness"};
constexpr const char* kLevels[]{"", " II", " III", " IV", " V", " VI", " VII", " VIII", " IX", " X"};

std::map<Effect, int> longest;
float widest = 0.0F;

std::string name(const ActiveEffect& effect) {
    const auto id = static_cast<std::size_t>(effect.id);
    std::string out = id < std::size(kNames) ? kNames[id] : "Effect " + std::to_string(id);
    if (effect.amplifier > 0 && effect.amplifier < static_cast<int>(std::size(kLevels))) {
        out += kLevels[effect.amplifier];
    }
    return out;
}

std::string icon(Effect id) {
    constexpr const char* kIcons[]{"",
                                   "speed",
                                   "slowness",
                                   "haste",
                                   "mining_fatigue",
                                   "strength",
                                   "",
                                   "",
                                   "jump_boost",
                                   "nausea",
                                   "regeneration",
                                   "resistance",
                                   "fire_resistance",
                                   "water_breathing",
                                   "invisibility",
                                   "blindness",
                                   "night_vision",
                                   "hunger",
                                   "weakness",
                                   "poison",
                                   "wither",
                                   "health_boost",
                                   "absorption",
                                   "",
                                   "levitation",
                                   "poison",
                                   "conduit_power",
                                   "slow_falling",
                                   "bad_omen",
                                   "village_hero",
                                   "darkness"};
    const auto index = static_cast<std::size_t>(id);
    if (index >= std::size(kIcons) || kIcons[index][0] == '\0') {
        return {};
    }
    return game_icons::resolve_effect(kIcons[index]);
}

std::string duration(int ticks) {
    const int total = ticks / 20;
    const int minutes = total / 60;
    const int seconds = total - minutes * 60;
    return (minutes < 10 ? "0" : "") + std::to_string(minutes) + ":" + (seconds < 10 ? "0" : "") +
        std::to_string(seconds);
}

void ring(const Frame& frame, float x, float y, float percent) {
    const ImVec2 center = frame.at(x - 1.0F + 11.0F, y - 1.0F + 11.0F);
    const float radius = canvas::u(10.0F);
    frame.draw->AddCircle(frame.at(x - 0.5F + 10.625F, y - 0.5F + 10.625F), canvas::u(9.7F), IM_COL32(0, 0, 0, 200), 48,
                          canvas::u(1.8F));
    const ImU32 color = theme::accent().start;
    const int start_vertex = frame.draw->VtxBuffer.Size;
    if (percent >= 100.0F) {
        frame.draw->AddCircle(center, radius, color, 48, canvas::u(2.5F));
    } else {
        const float start = -kPi * 0.5F;
        frame.draw->PathArcTo(center, radius, start, start - 2.0F * kPi * percent / 100.0F, 48);
        frame.draw->PathStroke(color, ImDrawFlags_None, canvas::u(2.0F));
    }
    theme::shade_accent(frame.draw, start_vertex, center.x - radius, center.x + radius);
}

// none of the bundled fonts has U+221E, so the endless timer is drawn as a lemniscate
constexpr float kInfinityWidth = 9.0F;

void infinity(const Frame& frame, float x, float y, ImU32 color) {
    constexpr int kPoints = 32;
    const ImVec2 center = frame.at(x + kInfinityWidth * 0.5F, y + 3.0F);
    const float half = canvas::u(kInfinityWidth * 0.5F);
    for (int point = 0; point <= kPoints; ++point) {
        const float t = 2.0F * kPi * static_cast<float>(point) / static_cast<float>(kPoints);
        const float denominator = 1.0F + std::sin(t) * std::sin(t);
        frame.draw->PathLineTo(
            {center.x + half * std::cos(t) / denominator, center.y + half * std::sin(t) * std::cos(t) / denominator});
    }
    frame.draw->PathStroke(color, ImDrawFlags_None, canvas::u(1.1F));
}

std::vector<ActiveEffect> sample_effects() {
    longest[Effect::speed] = 10000;
    longest[Effect::slowness] = 10000;
    longest[Effect::fire_resistance] = 10000;
    return {{Effect::speed, 0, 6500}, {Effect::slowness, 0, 5000}, {Effect::fire_resistance, 0, 1000}};
}

}

void render_potion_status() {
    auto* self = client::feature::Manager::instance().find<client::feature::impl::overlay::PotionStatus>();
    if (self == nullptr || !self->is_enabled()) {
        return;
    }
    auto status = engine::sdk::actor::local_status();
    std::vector<ActiveEffect> effects = std::move(status.effects);
    if (effects.empty() && editing()) {
        effects = sample_effects();
    }
    std::erase_if(longest, [&](const auto& entry) {
        return std::none_of(effects.begin(), effects.end(), [&](const ActiveEffect& effect) {
            return effect.id == entry.first;
        });
    });
    std::vector<ActiveEffect> shown;
    for (const auto& effect : effects) {
        int& max = longest[effect.id];
        max = std::max(max, effect.duration);
        const bool negative = engine::sdk::actor::is_negative(effect.id);
        if ((negative && self->show_negative()) || (!negative && self->show_positive())) {
            shown.push_back(effect);
        }
    }

    const float height = shown.empty() ? (editing() ? 20.0F : 0.0F) : 2.0F + static_cast<float>(shown.size()) * kRow;
    const Frame frame = begin(*self, 40.0F + widest, height, {4.0F, 185.0F}, self->background());
    widest = 0.0F;
    float y = 0.0F;
    for (const auto& effect : shown) {
        const float percent = effect.duration < 0
            ? 100.0F
            : static_cast<float>(effect.duration) / static_cast<float>(std::max(1, longest[effect.id])) * 100.0F;
        ring(frame, 6.0F, y + 6.0F, percent);
        if (const std::string texture = icon(effect.id); !texture.empty()) {
            canvas::image_centered(frame.draw, texture, frame.at(16.5F, y + 16.5F), 14.0F, 14.0F, IM_COL32_WHITE);
        }
        rect(frame, 30.0F, y + 10.0F, 2.0F, 11.5F, IM_COL32(255, 255, 255, 51));
        const std::string label = name(effect);
        const bool endless = effect.duration < 0;
        const std::string time = endless ? std::string() : duration(effect.duration);
        const float time_width = endless ? kInfinityWidth : text_width(0.85F, time);
        widest = std::max({widest, std::ceil(text_width(0.85F, label)), std::ceil(time_width)});
        hud::text(frame, 0.85F, 35.0F, y + 9.0F - 2.0F, IM_COL32_WHITE, label);
        if (endless) {
            infinity(frame, 35.5F, y + 15.5F, IM_COL32(50, 50, 50, 150));
        } else {
            canvas::text(frame.draw, canvas::Font::regular, 0.85F, frame.at(35.5F, y + 15.5F),
                         IM_COL32(50, 50, 50, 150), time);
        }
        const int time_vertex = frame.draw->VtxBuffer.Size;
        if (endless) {
            infinity(frame, 35.0F, y + 15.0F, theme::accent().start);
        } else {
            hud::text(frame, 0.85F, 35.0F, y + 15.0F, theme::accent().start, time);
        }
        theme::shade_accent(frame.draw, time_vertex, frame.at(35.0F, 0.0F).x, frame.at(35.0F + time_width, 0.0F).x);
        y += kRow;
    }
}

}
