#include "modules/misc/antiBot/AntiBot.hpp"

#include "modules/Manager.hpp"

#include <cmath>
#include <cstdio>
#include <iterator>
#include <string_view>

namespace bigtittes::client::feature::impl::misc {
namespace {

constexpr auto kTick = std::chrono::milliseconds(50);
constexpr auto kForgetAfter = std::chrono::seconds(5);
constexpr int kMaxCatchUp = 10;
constexpr std::string_view kSection = "\xC2\xA7";
constexpr char kColorCodes[]{'a', '4', 'c', '6', 'e', '2', 'b', '3', '1', '9', 'd', '5', 'f', '7', '8', '0', 'd'};
constexpr float kFarSpawn = 3.0F;
constexpr int kRedSpawnScore = -20;

bool unformatted(std::string_view name) {
    for (std::size_t at = name.find(kSection); at != std::string_view::npos;
         at = name.find(kSection, at + kSection.size())) {
        if (at + kSection.size() < name.size() && name[at + kSection.size()] != 'r') {
            return false;
        }
    }
    return true;
}
constexpr int kTrustedScore = 15;

}

AntiBot::AntiBot() : Base("misc.antibot", "TargetFilter", Category::misc) {
    describe("Chooses which entities modules are allowed to target");
    recolor_visuals_.depends_on(teams_by_color_);
    auto_detect_.depends_on(teams_by_color_);
    team_color_.depends_on(auto_detect_, {0});
    teams_by_color_.describe("Ignore players with the selected name color\nThis is not guaranteed to be accurate - "
                             "team colors depend on the server implementation");
    recolor_visuals_.describe("Changes colors of visuals(Tracers, ESP) to their according team color");
    auto_detect_.describe("Automatically detects your team color\nThis is not guaranteed to be accurate, this relies "
                          "on the server giving you the same name color as your teammates");
    team_color_.describe("Uses this color to determine your team");
    teams_by_armor_.describe("Ignores players wearing a full set of leather armor dyed like yours");
    anti_bot_.describe("Prevents modules from attacking bots");
}

char AntiBot::name_color(std::string_view tag) {
    char color = kNoColor;
    bool pending = false;
    char candidate = kNoColor;
    for (std::size_t at = 0; at < tag.size(); ++at) {
        if (tag.substr(at, kSection.size()) == kSection && at + kSection.size() < tag.size()) {
            const char code = tag[at + kSection.size()];
            if ((code >= '0' && code <= '9') || (code >= 'a' && code <= 'f')) {
                candidate = code;
                pending = true;
            }
            at += kSection.size();
            continue;
        }
        if (pending && tag[at] != ' ') {
            color = candidate;
            pending = false;
        }
    }
    return color;
}

std::optional<std::array<float, 3>> AntiBot::visual_team_color(std::string_view tag) const {
    if (!is_enabled() || !teams_by_color_.value() || !recolor_visuals_.value() || !tag.starts_with(kSection)) {
        return std::nullopt;
    }
    const char code = name_color(tag);
    switch (code) {
    case '4':
        return std::array{1.0F, 0.0F, 0.0F};
    case 'c':
        return std::array{1.0F, 0.33F, 0.33F};
    case '6':
        return std::array{1.0F, 0.66F, 0.0F};
    case 'e':
        return std::array{1.0F, 1.0F, 0.33F};
    case '2':
        return std::array{0.0F, 0.66F, 0.0F};
    case 'a':
        return std::array{0.33F, 1.0F, 0.33F};
    case 'b':
        return std::array{0.33F, 1.0F, 1.0F};
    case '3':
        return std::array{0.0F, 0.66F, 0.66F};
    case '1':
        return std::array{0.0F, 0.0F, 0.66F};
    case '9':
        return std::array{0.33F, 0.33F, 1.0F};
    case 'd':
        return std::array{1.0F, 0.33F, 1.0F};
    case '5':
        return std::array{0.66F, 0.0F, 0.66F};
    case 'f':
        return std::array{1.0F, 1.0F, 1.0F};
    case '7':
        return std::array{0.66F, 0.66F, 0.66F};
    case '8':
        return std::array{0.33F, 0.33F, 0.33F};
    case '0':
        return std::array{0.0F, 0.0F, 0.0F};
    default:
        return std::nullopt;
    }
}

bool AntiBot::detect_team_color(std::string_view own_tag, std::string_view& detected) {
    if (!is_enabled() || !teams_by_color_.value() || !auto_detect_.value()) {
        detected_color_ = kNoColor;
        return false;
    }
    const char color = name_color(own_tag);
    if (color == detected_color_) {
        return false;
    }
    detected_color_ = color;
    detected = "None";
    for (std::size_t index = 0; index < std::size(kColorCodes); ++index) {
        if (kColorCodes[index] == color) {
            detected = team_color_.options()[index];
        }
    }
    return true;
}

bool AntiBot::is_teammate(std::string_view own_tag, std::string_view other_tag) const {
    if (!is_enabled() || !teams_by_color_.value()) {
        return false;
    }
    const char own = auto_detect_.value() ? name_color(own_tag) : kColorCodes[team_color_.index()];
    return own != kNoColor && name_color(other_tag) == own;
}

thread_local char reason[96]{};

std::string_view AntiBot::last_reason() {
    return reason;
}

bool AntiBot::is_bot(const Sample& sample) {
    std::snprintf(reason, sizeof(reason), "ok");
    if (!is_enabled() || !anti_bot_.value()) {
        return false;
    }
    const auto now = Clock::now();
    std::lock_guard lock(mutex_);
    if (now - swept_at_ >= std::chrono::seconds(1)) {
        swept_at_ = now;
        std::erase_if(tracks_, [now](const auto& entry) {
            return now - entry.second.last_seen > kForgetAfter;
        });
    }

    auto [found, inserted] = tracks_.try_emplace(sample.identifier);
    Track& track = found->second;
    const std::string red = std::string(kSection) + 'c';
    if (inserted && sample.distance > kFarSpawn && sample.name_tag.find(red) != std::string::npos) {
        track.score = kRedSpawnScore;
    }
    track.last_seen = now;
    if (track.scored_at == Clock::time_point{} || now - track.scored_at > kTick * kMaxCatchUp) {
        track.scored_at = now - kTick;
    }
    const float vertical = std::abs(sample.vertical_motion);
    for (; now - track.scored_at >= kTick; track.scored_at += kTick) {
        if (sample.standing) {
            track.score += vertical < 0.05F ? (sample.on_ground ? 1 : 3) : 1;
        } else if (vertical > 0.1F || (sample.on_ground && (vertical == 0.0F || vertical > 0.5F))) {
            track.score -= sample.on_ground ? 4 : 1;
        }
    }
    if (sample.invisible) {
        std::snprintf(reason, sizeof(reason), "bot: invisible");
        return true;
    }
    if (!sample.name_tag.empty() && sample.name_tag.find("[NPC]") != std::string::npos) {
        std::snprintf(reason, sizeof(reason), "bot: [NPC] in name");
        return true;
    }
    if (!sample.name_tag.empty() && unformatted(sample.name_tag)) {
        std::snprintf(reason, sizeof(reason), "bot: name has no color");
        return true;
    }
    return false;
}

const Registration<AntiBot> registration;

}
