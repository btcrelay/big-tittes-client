#include "modules/hud/scoreboard/Scoreboard.hpp"

#include "modules/Manager.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <vector>

namespace bigtittes::client::feature::impl::overlay {

Scoreboard::Scoreboard() : Base("overlay.scoreboard", "Scoreboard", Category::hud) {
    describe("Allows you to edit the Minecraft scoreboard");
    show_score_numbers_.describe("Shows the red score numbers on the vanilla sidebar");
    replacements_.describe("Replaces scoreboard text, write entries as find>replace");
}

namespace {

constexpr std::string_view kSection = "\xC2\xA7";

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

// same as the reference: match the visible text, splice into the raw one so the color codes around it survive
std::string replace_once(const std::string& text, std::string_view find, std::string_view with) {
    if (find.empty()) {
        return text;
    }
    std::vector<std::size_t> visible;
    std::string stripped;
    for (std::size_t at = 0; at < text.size();) {
        if (text.compare(at, kSection.size(), kSection) == 0) {
            at += kSection.size() + 1;
            continue;
        }
        visible.push_back(at);
        stripped.push_back(text[at++]);
    }
    const std::size_t match = lower(stripped).find(lower(find));
    if (match == std::string::npos) {
        return text;
    }
    const std::size_t start = visible[match];
    const std::size_t end = visible[match + find.size() - 1] + 1;
    return text.substr(0, start) + std::string(with) + text.substr(end);
}

}

std::string Scoreboard::replace(std::string text) const {
    for (const auto& entry : replacements_.entries()) {
        const std::size_t split = entry.name.find('>');
        if (entry.enabled && split != std::string::npos) {
            text = replace_once(text, std::string_view(entry.name).substr(0, split),
                                std::string_view(entry.name).substr(split + 1));
        }
    }
    return text;
}

const Registration<Scoreboard> registration;

}
