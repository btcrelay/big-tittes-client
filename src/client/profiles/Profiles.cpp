#include "client/profiles/Profiles.hpp"

#include "modules/Manager.hpp"
#include "client/macros/Macros.hpp"
#include "platform/config/Profile.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <random>
#include <set>

namespace bigtittes::client::profiles {
namespace {

// a profile's copy of the live keys lives under profiles.data.<id>.<key>
constexpr std::string_view kData = "profiles.data.";

std::vector<Profile> entries;
std::string active_id;
// the draft is active but not listed yet; previous is what discarding it goes back to
Profile draft;
std::string previous_id;
bool loaded = false;
std::uint64_t loads = 0;

std::int64_t now() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string new_id() {
    static std::mt19937_64 random{std::random_device{}()};
    static constexpr char digits[] = "0123456789abcdef";
    std::string id(16, '0');
    std::uint64_t bits = random();
    for (char& c : id) {
        c = digits[bits & 0xF];
        bits >>= 4;
    }
    return id;
}

std::string clean_name(std::string_view name) {
    std::string out;
    for (const char c : name) {
        if (c != '\t' && c != '\n' && c != '\r') {
            out.push_back(c);
        }
    }
    out.erase(0, out.find_first_not_of(' '));
    out.erase(out.find_last_not_of(' ') + 1);
    if (out.size() > kMaxName) {
        out.resize(kMaxName);
    }
    return out;
}

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::string data_prefix(std::string_view id) {
    std::string prefix(kData);
    prefix += id;
    prefix += '.';
    return prefix;
}

bool non_hud(const feature::Base& feature) {
    return feature.category() != feature::Category::overlay && !feature::is_hud_module(feature.category());
}

// enabled keys of the modules auto-load decides about
std::set<std::string, std::less<>> module_state_keys() {
    std::set<std::string, std::less<>> out;
    for (const auto& feature : feature::Manager::instance().features()) {
        if (non_hud(*feature)) {
            out.insert(std::string(feature->id()) + ".enabled");
        }
    }
    return out;
}

// friends and the gui's own settings stay global; frame positions only follow a profile when asked to
bool belongs_to_profile(std::string_view key) {
    if (key.starts_with("profiles.") || key.starts_with("friends.")) {
        return false;
    }
    const bool frame = key.starts_with("gui.frame.") || key.starts_with("hud.") || key.starts_with("touch.");
    if (frame) {
        return frames_per_profile();
    }
    return !key.starts_with("gui.");
}

void save_index() {
    std::string text;
    for (const Profile& entry : entries) {
        text += entry.id + '\t' + std::to_string(entry.bind) + '\t' + (entry.visible ? '1' : '0') + '\t' +
            std::to_string(entry.updated) + '\t' + entry.name + '\n';
    }
    platform::config::set_string("profiles.list", text);
    platform::config::set_string("profiles.active", active_id);
}

void load_index() {
    entries.clear();
    const std::string text = platform::config::get_string("profiles.list", "");
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        std::string_view line(text.data() + start, end - start);
        start = end + 1;
        std::string_view fields[5];
        int count = 0;
        while (count < 5) {
            const std::size_t tab = count == 4 ? std::string_view::npos : line.find('\t');
            fields[count++] = line.substr(0, tab);
            if (tab == std::string_view::npos) {
                break;
            }
            line.remove_prefix(tab + 1);
        }
        if (count != 5 || fields[0].empty()) {
            continue;
        }
        Profile entry;
        entry.id = std::string(fields[0]);
        entry.bind = std::atoi(std::string(fields[1]).c_str());
        entry.visible = fields[2] != "0";
        entry.updated = std::strtoll(std::string(fields[3]).c_str(), nullptr, 10);
        entry.name = clean_name(fields[4]);
        entries.push_back(std::move(entry));
    }
    active_id = platform::config::get_string("profiles.active", "");
}

Profile* find(std::string_view id) {
    for (Profile& entry : entries) {
        if (entry.id == id) {
            return &entry;
        }
    }
    return !draft.id.empty() && draft.id == id ? &draft : nullptr;
}

void erase_data(std::string_view id) {
    for (const auto& key : platform::config::keys(data_prefix(id))) {
        platform::config::erase(key);
    }
}

// the live settings become the profile's saved state
void capture(std::string_view id) {
    const std::string prefix = data_prefix(id);
    erase_data(id);
    for (const auto& key : platform::config::keys("")) {
        if (belongs_to_profile(key)) {
            platform::config::copy(key, prefix + key);
        }
    }
    if (Profile* entry = find(id)) {
        entry->updated = now();
    }
}

void copy_data(std::string_view from, std::string_view to) {
    const std::string source = data_prefix(from);
    const std::string target = data_prefix(to);
    erase_data(to);
    for (const auto& key : platform::config::keys(source)) {
        platform::config::copy(key, target + key.substr(source.size()));
    }
}

// resets the live settings to the profile's: everything it doesn't store falls back to its default
void apply(std::string_view id) {
    const auto states = module_state_keys();
    const bool states_follow = auto_load();
    for (const auto& key : platform::config::keys("")) {
        if (belongs_to_profile(key) && (states_follow || !states.contains(key))) {
            platform::config::erase(key);
        }
    }
    const std::string prefix = data_prefix(id);
    for (const auto& key : platform::config::keys(prefix)) {
        const std::string_view live = std::string_view(key).substr(prefix.size());
        if (belongs_to_profile(live) && (states_follow || !states.contains(live))) {
            platform::config::copy(key, live);
        }
    }
    for (const auto& feature : feature::Manager::instance().features()) {
        feature->reload(true);
    }
    macros::load();
    ++loads;
}

void load(std::string_view id) {
    active_id = std::string(id);
    apply(id);
    save_index();
}

void ensure_loaded() {
    if (!loaded) {
        load_index();
        loaded = true;
    }
}

struct Preset {
    std::string_view name;
    std::vector<std::string_view> favorites;
};

// bedrock is all post-1.9 combat, so the modern preset is the one that starts selected
void create_presets() {
    const Preset presets[] = {
        {"Modern PVP",
         {"combat.triggerbot", "combat.aimassist", "player.hitswap", "combat.automace", "combat.sprint",
          "combat.crystalaura", "player.autototem", "misc.autoanchor", "misc.windcharge"}},
        {"Classic PVP",
         {"combat.aimassist", "combat.autoclicker", "combat.jumpreset", "combat.hitselect", "combat.sprint",
          "player.backtrack"}},
    };
    for (const Preset& preset : presets) {
        for (const auto& feature : feature::Manager::instance().features()) {
            feature->set_favorite(std::find(preset.favorites.begin(), preset.favorites.end(), feature->id()) !=
                                  preset.favorites.end());
        }
        Profile entry;
        entry.id = new_id();
        entry.name = std::string(preset.name);
        entries.push_back(entry);
        capture(entry.id);
    }
    load(entries.front().id);
}

}

void init() {
    platform::config::Batch batch;
    ensure_loaded();
    if (entries.empty()) {
        create_presets();
    } else if (find(active_id) == nullptr) {
        load(entries.front().id);
    }
}

std::vector<Profile> list() {
    ensure_loaded();
    return entries;
}

Profile active() {
    ensure_loaded();
    if (const Profile* entry = find(active_id)) {
        return *entry;
    }
    return {};
}

bool is_active(std::string_view id) {
    return active_id == id;
}

bool name_taken(std::string_view name) {
    ensure_loaded();
    const std::string wanted = lower(clean_name(name));
    return std::any_of(entries.begin(), entries.end(),
                       [&](const Profile& entry) { return lower(entry.name) == wanted; });
}

void select(std::string_view id) {
    ensure_loaded();
    if (active_id == id || find(id) == nullptr) {
        return;
    }
    platform::config::Batch batch;
    if (find(active_id) != nullptr) {
        capture(active_id);
    }
    load(id);
}

void rename(std::string_view id, std::string_view name) {
    Profile* entry = find(id);
    const std::string clean = clean_name(name);
    if (entry != nullptr && !clean.empty()) {
        entry->name = clean;
        save_index();
    }
}

void set_bind(std::string_view id, int key) {
    if (Profile* entry = find(id)) {
        entry->bind = key;
        save_index();
    }
}

void set_visible(std::string_view id, bool visible) {
    // the active profile always shows
    if (Profile* entry = find(id); entry != nullptr && !is_active(id)) {
        entry->visible = visible;
        save_index();
    }
}

void move(std::string_view id, std::size_t index) {
    const auto found =
        std::find_if(entries.begin(), entries.end(), [&](const Profile& entry) { return entry.id == id; });
    if (found == entries.end()) {
        return;
    }
    Profile entry = std::move(*found);
    entries.erase(found);
    entries.insert(entries.begin() + static_cast<std::ptrdiff_t>(std::min(index, entries.size())), std::move(entry));
    save_index();
}

void remove(std::string_view id) {
    if (is_active(id)) {
        return;
    }
    const auto found =
        std::find_if(entries.begin(), entries.end(), [&](const Profile& entry) { return entry.id == id; });
    if (found == entries.end()) {
        return;
    }
    platform::config::Batch batch;
    erase_data(id);
    entries.erase(found);
    save_index();
}

std::vector<std::string> enabled_modules(std::string_view id) {
    // the active profile's saved copy is only refreshed when it's left, so read it live
    const std::string prefix = is_active(id) ? std::string() : data_prefix(id);
    std::vector<std::string> out;
    for (const auto& feature : feature::Manager::instance().features()) {
        if (non_hud(*feature) &&
            platform::config::get_bool(prefix + std::string(feature->id()) + ".enabled", false)) {
            out.emplace_back(feature->name());
        }
    }
    return out;
}

void enable_modules(std::string_view id) {
    const std::string prefix = data_prefix(id);
    for (const auto& feature : feature::Manager::instance().features()) {
        if (non_hud(*feature) && feature->available() &&
            platform::config::get_bool(prefix + std::string(feature->id()) + ".enabled", false)) {
            feature->set_enabled(true);
        }
    }
}

void begin_draft() {
    ensure_loaded();
    if (drafting()) {
        return;
    }
    platform::config::Batch batch;
    const Profile current = active();
    capture(current.id);
    previous_id = current.id;
    draft = {};
    draft.id = new_id();
    draft.name = current.name;
    draft.updated = now();
    copy_data(current.id, draft.id);
    // same state as the one it came from, so nothing needs reloading
    active_id = draft.id;
}

bool drafting() {
    return !draft.id.empty();
}

bool commit_draft(std::string_view name) {
    const std::string clean = clean_name(name);
    if (!drafting() || clean.empty() || name_taken(clean)) {
        return false;
    }
    draft.name = clean;
    entries.insert(entries.begin(), draft);
    active_id = draft.id;
    draft = {};
    previous_id.clear();
    save_index();
    return true;
}

void discard_draft() {
    if (!drafting()) {
        return;
    }
    platform::config::Batch batch;
    const std::string dropped = draft.id;
    draft = {};
    erase_data(dropped);
    const std::string back = find(previous_id) != nullptr ? previous_id : entries.empty() ? "" : entries.front().id;
    previous_id.clear();
    if (back.empty()) {
        active_id.clear();
        return;
    }
    // anything changed while drafting belonged to the draft
    load(back);
}

bool auto_load() {
    return platform::config::get_bool("profiles.auto_load", true);
}

void set_auto_load(bool enabled) {
    platform::config::set_bool("profiles.auto_load", enabled);
}

bool frames_per_profile() {
    return platform::config::get_bool("profiles.frames", false);
}

void set_frames_per_profile(bool enabled) {
    platform::config::set_bool("profiles.frames", enabled);
}

std::uint64_t generation() {
    return loads;
}

}
