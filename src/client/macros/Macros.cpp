#include "client/macros/Macros.hpp"

#include "platform/config/Profile.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cctype>
#include <cstdlib>
#include <mutex>

namespace bigtittes::client::macros {
namespace {

constexpr std::size_t kMaxMacros = 64;
constexpr int kFields = 7;

std::mutex mutex;
std::vector<Macro> entries;
std::atomic<int> pending = 0;

// strtod, not from_chars: floating from_chars only exists from iOS 26 and the device build targets 15
double number(std::string_view text, double fallback) {
    const std::string copy(text);
    char* end = nullptr;
    const double value = std::strtod(copy.c_str(), &end);
    return end != copy.c_str() ? value : fallback;
}

// one macro per line, tab separated: name, bind, delay low/high, double click, its delay low/high
void save_locked() {
    std::string text;
    for (const Macro& entry : entries) {
        text += entry.name + '\t' + std::to_string(entry.bind) + '\t' + std::to_string(entry.delay_low) + '\t' +
            std::to_string(entry.delay_high) + '\t' + (entry.double_click ? '1' : '0') + '\t' +
            std::to_string(entry.double_click_low) + '\t' + std::to_string(entry.double_click_high) + '\n';
    }
    platform::config::set_string("macros.list", text);
}

}

Kind kind_of(std::string_view name) {
    if (name.starts_with("fishing rod")) {
        return Kind::fishing_rod;
    }
    return name.starts_with("/") ? Kind::command : Kind::item;
}

void load() {
    std::lock_guard lock(mutex);
    entries.clear();
    const std::string text = platform::config::get_string("macros.list", "");
    std::size_t start = 0;
    while (start < text.size() && entries.size() < kMaxMacros) {
        const std::size_t end = std::min(text.find('\n', start), text.size());
        std::string_view line(text.data() + start, end - start);
        std::string_view fields[kFields];
        int count = 0;
        while (count < kFields) {
            const std::size_t tab = line.find('\t');
            fields[count++] = line.substr(0, tab);
            if (tab == std::string_view::npos) {
                break;
            }
            line.remove_prefix(tab + 1);
        }
        if (count == kFields && !fields[0].empty()) {
            entries.push_back({std::string(fields[0]), static_cast<int>(number(fields[1], 0.0)),
                               number(fields[2], 100.0), number(fields[3], 200.0), fields[4] == "1",
                               number(fields[5], 100.0), number(fields[6], 200.0)});
        }
        start = end + 1;
    }
}

std::vector<Macro> list() {
    std::lock_guard lock(mutex);
    return entries;
}

bool exists(std::string_view name) {
    std::lock_guard lock(mutex);
    return std::any_of(entries.begin(), entries.end(), [name](const Macro& entry) {
        return entry.name == name;
    });
}

void add(Macro macro) {
    std::lock_guard lock(mutex);
    if (entries.size() < kMaxMacros && std::none_of(entries.begin(), entries.end(), [&macro](const Macro& entry) {
            return entry.name == macro.name;
        })) {
        entries.push_back(std::move(macro));
        save_locked();
    }
}

void update(std::size_t index, const Macro& macro) {
    std::lock_guard lock(mutex);
    if (index < entries.size()) {
        entries[index] = macro;
        save_locked();
    }
}

void remove(std::size_t index) {
    std::lock_guard lock(mutex);
    if (index < entries.size()) {
        entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(index));
        save_locked();
    }
}

void trigger(int bind) {
    pending = bind;
}

std::optional<int> take_trigger() {
    const int bind = pending.exchange(0);
    return bind == 0 ? std::nullopt : std::optional<int>(bind);
}

}
