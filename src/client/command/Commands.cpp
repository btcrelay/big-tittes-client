#include "client/command/Commands.hpp"

#include "modules/Manager.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"
#include "modules/setting/Text.hpp"
#include "engine/hook/chat/Cheats.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/network/Chat.hpp"
#include "engine/sdk/world/Session.hpp"
#include "rendering/ui/Notification.hpp"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace bigtittes::client::command {
namespace {

enum class Kind { info, warning, alert };

thread_local void* reply_model = nullptr;

struct ReplyScope {
    explicit ReplyScope(void* model) : previous(std::exchange(reply_model, model)) {}
    ~ReplyScope() {
        reply_model = previous;
    }

    void* previous;
};

std::string lower(std::string_view text) {
    std::string out;
    for (const char c : text) {
        if (c != ' ' && c != '_') {
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }
    return out;
}

std::vector<std::string_view> split(std::string_view line) {
    std::vector<std::string_view> words;
    while (!line.empty()) {
        const std::size_t begin = line.find_first_not_of(" \t");
        if (begin == std::string_view::npos) {
            break;
        }
        line.remove_prefix(begin);
        const std::size_t end = line.find_first_of(" \t");
        words.push_back(line.substr(0, end));
        line.remove_prefix(end == std::string_view::npos ? line.size() : end);
    }
    return words;
}

void reply(Kind kind, const std::string& text) {
    namespace network = engine::sdk::network;
    constexpr std::string_view kSection = "\xC2\xA7";
    std::string line(network::chat_marker);
    line += network::chat_prefix;
    line += network::chat_separator;
    line += kSection;
    line += kind == Kind::info ? "f" : "c";
    line += text;
    if (network::print_chat(line, reply_model)) {
        return;
    }
    namespace notification = rendering::ui::notification;
    const auto tone = kind == Kind::info ? notification::Kind::info
        : kind == Kind::warning ? notification::Kind::warning : notification::Kind::alert;
    notification::push(tone, "BigTittes", text);
}

feature::Base* find_feature(std::string_view name) {
    const std::string wanted = lower(name);
    for (const auto& feature : feature::Manager::instance().features()) {
        if (feature->available() && !feature->broken() && lower(feature->name()) == wanted) {
            return feature.get();
        }
    }
    return nullptr;
}

// ImGui's own key names ("I", "F4", "LeftShift", "Mouse4"...), matched without case
int find_key(std::string_view name) {
    const std::string wanted = lower(name);
    for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key) {
        if (lower(ImGui::GetKeyName(static_cast<ImGuiKey>(key))) == wanted) {
            return key;
        }
    }
    return 0;
}

void bind(const std::vector<std::string_view>& args) {
    // a keyboard bind means nothing without a keyboard; touch builds bind through the module's on-screen button
    if ((ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_IsTouchScreen) != 0) {
        reply(Kind::alert, ".bind only works on PC");
        return;
    }
    if (args.size() != 3) {
        reply(Kind::warning, "Usage: .bind <module> <key|none>");
        return;
    }
    feature::Base* feature = find_feature(args[1]);
    if (feature == nullptr) {
        reply(Kind::warning, "No module named " + std::string(args[1]));
        return;
    }
    if (lower(args[2]) == "none") {
        feature->set_bind(0);
        reply(Kind::info, "Unbound " + std::string(feature->name()));
        return;
    }
    const int key = find_key(args[2]);
    if (key == 0) {
        reply(Kind::warning, "Unknown key " + std::string(args[2]));
        return;
    }
    feature->set_bind(key);
    reply(Kind::info, "Bound " + std::string(feature->name()) + " to " + ImGui::GetKeyName(static_cast<ImGuiKey>(key)));
}

// strtod, not from_chars: floating from_chars only exists from iOS 26 and the device build targets 15
std::optional<double> number(std::string_view text) {
    const std::string copy(text);
    char* end = nullptr;
    const double value = std::strtod(copy.c_str(), &end);
    return !copy.empty() && end == copy.c_str() + copy.size() ? std::optional<double>(value) : std::nullopt;
}

void toggle(const std::vector<std::string_view>& args) {
    if (args.size() != 2) {
        reply(Kind::warning, "Usage: .toggle <module>");
        return;
    }
    feature::Base* feature = find_feature(args[1]);
    if (feature == nullptr) {
        reply(Kind::warning, "No module named " + std::string(args[1]));
        return;
    }
    feature->set_enabled(!feature->is_enabled());
    reply(Kind::info, std::string(feature->is_enabled() ? "Enabled " : "Disabled ") + std::string(feature->name()));
}

void binds() {
    std::string list;
    for (const auto& feature : feature::Manager::instance().features()) {
        if (feature->bind() != 0) {
            list += (list.empty() ? "" : ", ") + std::string(feature->name()) + " [" +
                ImGui::GetKeyName(static_cast<ImGuiKey>(feature->bind())) + "]";
        }
    }
    reply(Kind::info, list.empty() ? std::string("No modules are bound") : "Binds: " + list);
}

void panic() {
    int count = 0;
    for (const auto& feature : feature::Manager::instance().features()) {
        if (feature->is_enabled()) {
            feature->set_enabled(false);
            ++count;
        }
    }
    reply(Kind::info, "Disabled " + std::to_string(count) + (count == 1 ? " module" : " modules"));
}

feature::setting::Base* find_setting(const feature::Base& feature, std::string_view name) {
    const std::string wanted = lower(name);
    for (auto* value : feature.settings()) {
        if (lower(value->name()) == wanted || lower(value->id()) == wanted) {
            return value;
        }
    }
    return nullptr;
}

// value forms: true/false/on/off for toggles, a number, "low-high" for ranges, a mode name, or free text
void set(const std::vector<std::string_view>& args, std::string_view line) {
    using feature::setting::Kind;
    if (args.size() < 4) {
        reply(::bigtittes::client::command::Kind::warning, "Usage: .set <module> <setting> <value>");
        return;
    }
    feature::Base* feature = find_feature(args[1]);
    if (feature == nullptr) {
        reply(::bigtittes::client::command::Kind::warning, "No module named " + std::string(args[1]));
        return;
    }
    feature::setting::Base* value = find_setting(*feature, args[2]);
    if (value == nullptr) {
        reply(::bigtittes::client::command::Kind::warning,
              std::string(feature->name()) + " has no setting " + std::string(args[2]));
        return;
    }
    const std::string input = lower(args[3]);
    std::string shown;
    switch (value->kind()) {
    case Kind::boolean: {
        auto& toggle_value = static_cast<feature::setting::Boolean&>(*value);
        if (input == "true" || input == "on" || input == "1") {
            toggle_value.set_value(true);
        } else if (input == "false" || input == "off" || input == "0") {
            toggle_value.set_value(false);
        } else {
            reply(::bigtittes::client::command::Kind::warning, "Expected true or false");
            return;
        }
        shown = toggle_value.value() ? "true" : "false";
        break;
    }
    case Kind::number: {
        auto& slider = static_cast<feature::setting::Number&>(*value);
        const auto parsed = number(args[3]);
        if (!parsed) {
            reply(::bigtittes::client::command::Kind::warning, "Expected a number");
            return;
        }
        slider.set_value(std::clamp(*parsed, slider.minimum(), slider.maximum()));
        shown = feature::setting::display_number(slider.value(), slider.step());
        break;
    }
    case Kind::range: {
        auto& range = static_cast<feature::setting::Range&>(*value);
        const std::size_t dash = args[3].find('-', 1);
        const auto low = number(args[3].substr(0, dash));
        const auto high = dash == std::string_view::npos ? low : number(args[3].substr(dash + 1));
        if (!low || !high) {
            reply(::bigtittes::client::command::Kind::warning, "Expected low-high, like 3.0-3.2");
            return;
        }
        const double first = std::clamp(std::min(*low, *high), range.minimum(), range.maximum());
        const double second = std::clamp(std::max(*low, *high), range.minimum(), range.maximum());
        range.set_values(first, second);
        shown = feature::setting::display_number(range.low(), range.step()) + "-" +
            feature::setting::display_number(range.high(), range.step());
        break;
    }
    case Kind::mode: {
        auto& mode = static_cast<feature::setting::Mode&>(*value);
        const auto options = mode.options();
        const auto found = std::find_if(options.begin(), options.end(), [&input](std::string_view option) {
            return lower(option) == input;
        });
        if (found == options.end()) {
            reply(::bigtittes::client::command::Kind::warning, "No mode " + std::string(args[3]));
            return;
        }
        mode.set_index(static_cast<int>(found - options.begin()));
        shown = std::string(mode.value());
        break;
    }
    case Kind::text: {
        // everything after the setting name, spaces included
        const std::size_t at = line.find(args[3], args[2].data() + args[2].size() - line.data());
        auto& text = static_cast<feature::setting::Text&>(*value);
        text.set_value(std::string(line.substr(at == std::string_view::npos ? 0 : at)));
        shown = text.value();
        break;
    }
    default:
        reply(::bigtittes::client::command::Kind::warning, "Use the menu for " + std::string(value->name()));
        return;
    }
    reply(::bigtittes::client::command::Kind::info,
          std::string(feature->name()) + " " + std::string(value->name()) + " set to " + shown);
}

struct Command {
    std::string_view name;
    std::string_view usage;
    std::string_view description;
    bool singleplayer = false;
};

constexpr Command kCommands[]{
    {"bind", ".bind <module> <key|none>", "Binds a module to a key"},
    {"binds", ".binds", "Lists every bound module"},
    {"give", ".give <item> [amount]", "Gives a vanilla item in singleplayer", true},
    {"help", ".help", "Lists the commands"},
    {"panic", ".panic", "Disables every module"},
    {"set", ".set <module> <setting> <value>", "Changes a module setting"},
    {"toggle", ".toggle <module>", "Enables or disables a module"},
};

bool in_singleplayer() {
    return engine::sdk::world::world_kind(engine::sdk::actor::local_player()) == engine::sdk::world::WorldKind::local;
}

void give(const std::vector<std::string_view>& args) {
    if (!in_singleplayer()) {
        reply(Kind::alert, ".give only works in singleplayer");
        return;
    }
    if (args.size() < 2 || args.size() > 3) {
        reply(Kind::warning, "Usage: .give <item> [amount]");
        return;
    }
    int amount = 1;
    if (args.size() == 3) {
        const auto text = args[2];
        const auto end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, amount);
        if (parsed.ec != std::errc{} || parsed.ptr != end || amount < 1) {
            reply(Kind::warning, "Expected a whole amount of 1 or more");
            return;
        }
    }
    auto request = "/give @s " + std::string(args[1]) + " " + std::to_string(amount);
    engine::hook::impl::chat_command::allow_next_command();
    if (!engine::sdk::network::send_chat(request)) {
        engine::hook::impl::chat_command::close_command_window();
        reply(Kind::warning, "Could not submit .give");
    }
}

void help() {
    std::string text = "Commands:";
    for (const Command& command : kCommands) {
        if (command.singleplayer && !in_singleplayer())
            continue;
        text += "\n" + std::string(command.usage) + " - " + std::string(command.description);
    }
    reply(Kind::info, text);
}

}

bool handle(std::string_view line, void* chat_model) {
    const auto start = line.find_first_not_of(" \t");
    if (start == std::string_view::npos || line[start] != '.') {
        return false;
    }
    line.remove_prefix(start);
    const auto args = split(line.substr(1));
    if (args.empty()) {
        return true;
    }
    const ReplyScope scope(chat_model);
    const std::string name = lower(args[0]);
    if (name == "bind") {
        bind(args);
    } else if (name == "binds") {
        binds();
    } else if (name == "give") {
        give(args);
    } else if (name == "help") {
        help();
    } else if (name == "panic") {
        panic();
    } else if (name == "set") {
        set(args, line);
    } else if (name == "toggle" || name == "t") {
        toggle(args);
    } else {
        reply(Kind::warning, "Unknown command ." + std::string(args[0]));
    }
    return true;
}

}
