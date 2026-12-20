#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/antiBot/AntiBot.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "rendering/ui/Notification.hpp"

#include <chrono>
#include <cstdio>
#include <optional>
#include <string>

namespace bigtittes::engine::hook::impl::teams {
namespace {

constexpr auto kInterval = std::chrono::milliseconds(500);

std::chrono::steady_clock::time_point checked_at{};

const char* dye_name(std::uint32_t color) {
    static constexpr struct {
        std::uint32_t color;
        const char* name;
    } dyes[]{{0xF9FFFE, "White"},      {0xF9801D, "Orange"}, {0xC74EBD, "Magenta"}, {0x3AB3DA, "Light Blue"},
             {0xFED83D, "Yellow"},     {0x80C71F, "Lime"},   {0xF38BAA, "Pink"},    {0x474F52, "Gray"},
             {0x9D9D97, "Light Gray"}, {0x169C9C, "Cyan"},   {0x8932B8, "Purple"},  {0x3C44AA, "Blue"},
             {0x835432, "Brown"},      {0x5E7C16, "Green"},  {0xB02E26, "Red"},     {0x1D1D21, "Black"}};
    for (const auto& dye : dyes) {
        if (dye.color == color) {
            return dye.name;
        }
    }
    return "Custom";
}

void tick() {
    const auto now = std::chrono::steady_clock::now();
    if (now - checked_at < kInterval) {
        return;
    }
    checked_at = now;
    auto* anti_bot = client::feature::Manager::instance().find<client::feature::impl::misc::AntiBot>();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (anti_bot == nullptr || player == 0) {
        return;
    }
    const std::string own = sdk::actor::name_tag(sdk::Actor::from_address(player));
    if (anti_bot->teams_by_armor()) {
        static std::optional<std::uint32_t> last_armor;
        const auto armor = targeting::armor_color(player, 0, true);
        if (armor != last_armor) {
            last_armor = armor;
            char text[64];
            if (armor) {
                std::snprintf(text, sizeof(text), "Detected armor color: %s (#%06X)", dye_name(*armor), *armor);
            } else {
                std::snprintf(text, sizeof(text), "No full dyed leather armor");
            }
            rendering::ui::notification::push(rendering::ui::notification::Kind::info, "Team armor", text, 3.0F);
        }
    }
    std::string_view detected;
    if (anti_bot->detect_team_color(own, detected)) {
        rendering::ui::notification::push(rendering::ui::notification::Kind::info, "Team color",
                                          "Detected team color: " + std::string(detected), 3.0F);
    }
}

void install() {
}

}

const Registration registration{install, tick};

}
