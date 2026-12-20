#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"

#include <array>
#include <chrono>
#include <optional>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>

namespace bigtittes::client::feature::impl::misc {

class AntiBot final : public Base {
public:
    struct Sample {
        std::uint32_t identifier = 0;
        float vertical_motion = 0.0F;
        bool on_ground = false;
        bool standing = false;
        bool invisible = false;
        float distance = 0.0F;
        std::string name_tag;
    };

    AntiBot();

    [[nodiscard]] bool is_bot(const Sample& sample);
    [[nodiscard]] bool is_teammate(std::string_view own_tag, std::string_view other_tag) const;
    [[nodiscard]] bool detect_team_color(std::string_view own_tag, std::string_view& detected);
    [[nodiscard]] static std::string_view last_reason();
    [[nodiscard]] bool teams_by_armor() const {
        return is_enabled() && teams_by_armor_.value();
    }
    // the name color before a player's name as an rgb colour for visuals (ESP, Tracers), when recolor visuals is on
    [[nodiscard]] std::optional<std::array<float, 3>> visual_team_color(std::string_view tag) const;

private:
    using Clock = std::chrono::steady_clock;

    static constexpr char kNoColor = 0;
    static constexpr std::string_view kSection = "\xC2\xA7";

    [[nodiscard]] static char name_color(std::string_view tag);

    struct Track {
        int score = 0;
        Clock::time_point scored_at{};
        Clock::time_point last_seen{};
    };

    setting::Boolean teams_by_color_{*this, "teams_by_color", "Teams by color", false};
    setting::Boolean recolor_visuals_{*this, "recolor_visuals", "Recolor visuals", false};
    setting::Boolean auto_detect_{*this, "auto_detect", "Auto-Detect color", true};
    setting::Mode team_color_{*this,
                              "team_color",
                              "Your team color",
                              {"Green", "Dark Red", "Red", "Gold", "Yellow", "Dark Green", "Aqua", "Dark Aqua",
                               "Dark Blue", "Blue", "Purple", "Dark Purple", "White", "Gray", "Dark Gray", "Black",
                               "Pink"}};

    setting::Boolean teams_by_armor_{*this, "teams_by_armor", "Teams by armor", false};
    setting::Boolean anti_bot_{*this, "anti_bot", "AntiBot", true};

    char detected_color_ = kNoColor;
    std::mutex mutex_;
    std::unordered_map<std::uint32_t, Track> tracks_;
    Clock::time_point swept_at_{};
};

}
