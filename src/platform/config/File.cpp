#include "platform/config/File.hpp"
#include "platform/config/Profile.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <locale>
#include <iomanip>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace bigtittes::platform::config {
namespace {

using Values = std::map<std::string, std::string, std::less<>>;

std::mutex profile_mutex;
int batch_depth = 0;
bool batch_dirty = false;

Values load_profile() {
    Values values;
    std::ifstream file(profile_path());
    std::string line;
    while (std::getline(file, line)) {
        const auto separator = line.find('=');
        if (separator != std::string::npos) {
            values.emplace(line.substr(0, separator), line.substr(separator + 1));
        }
    }
    return values;
}

Values& profile() {
    static Values values = load_profile();
    return values;
}

void save_profile() {
    if (batch_depth > 0) {
        batch_dirty = true;
        return;
    }
    const auto destination = profile_path();
    auto temporary = destination;
    temporary += ".tmp";
    std::ofstream file(temporary, std::ios::trunc);
    if (!file) {
        return;
    }
    for (const auto& [key, value] : profile()) {
        file << key << '=' << value << '\n';
    }
    file.close();
    std::error_code error;
    if (file) {
        std::filesystem::rename(temporary, destination, error);
    }
    if (!file || error) {
        std::filesystem::remove(temporary, error);
    }
}

const std::string* find_value(std::string_view key) {
    const auto found = profile().find(key);
    return found == profile().end() ? nullptr : &found->second;
}

void set_value(std::string_view key, std::string value) {
    profile().insert_or_assign(std::string(key), std::move(value));
    save_profile();
}

}

bool get_bool(std::string_view key, bool fallback) {
    std::lock_guard lock(profile_mutex);
    const auto* value = find_value(key);
    if (value == nullptr) {
        return fallback;
    }
    return *value == "true" ? true : *value == "false" ? false : fallback;
}

void set_bool(std::string_view key, bool value) {
    std::lock_guard lock(profile_mutex);
    set_value(key, value ? "true" : "false");
}

double get_number(std::string_view key, double fallback) {
    std::lock_guard lock(profile_mutex);
    const auto* value = find_value(key);
    if (value == nullptr) {
        return fallback;
    }

    std::istringstream input(*value);
    input.imbue(std::locale::classic());
    double result = 0;
    if (!(input >> result) || !std::isfinite(result)) {
        return fallback;
    }
    input >> std::ws;
    return input.eof() ? result : fallback;
}

int get_integer(std::string_view key, int fallback) {
    const double value = get_number(key, fallback);
    if (value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max() ||
        std::trunc(value) != value) {
        return fallback;
    }
    return static_cast<int>(value);
}

void set_number(std::string_view key, double value) {
    std::lock_guard lock(profile_mutex);
    if (!std::isfinite(value)) {
        return;
    }
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(std::numeric_limits<double>::max_digits10) << value;
    set_value(key, output.str());
}

std::array<float, 4> get_color(std::string_view key, const std::array<float, 4>& fallback) {
    std::lock_guard lock(profile_mutex);
    const auto* value = find_value(key);
    if (value == nullptr) {
        return fallback;
    }

    std::array<float, 4> result{};
    std::istringstream stream(*value);
    stream.imbue(std::locale::classic());
    for (auto& channel : result) {
        if (!(stream >> channel) || !std::isfinite(channel)) {
            return fallback;
        }
        channel = std::clamp(channel, 0.0F, 1.0F);
    }
    stream >> std::ws;
    return stream.eof() ? result : fallback;
}

void set_color(std::string_view key, const std::array<float, 4>& value) {
    std::lock_guard lock(profile_mutex);
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (!std::isfinite(value[index])) {
            return;
        }
        stream << (index == 0 ? "" : " ") << std::clamp(value[index], 0.0F, 1.0F);
    }
    set_value(key, stream.str());
}

// the file is one key=value per line, so newlines in a value are stored as \n (and a backslash as \\)
std::string get_string(std::string_view key, std::string_view fallback) {
    std::lock_guard lock(profile_mutex);
    const auto* value = find_value(key);
    if (value == nullptr) {
        return std::string(fallback);
    }
    std::string out;
    out.reserve(value->size());
    for (std::size_t at = 0; at < value->size(); ++at) {
        const char c = (*value)[at];
        if (c == '\\' && at + 1 < value->size() && ((*value)[at + 1] == 'n' || (*value)[at + 1] == '\\')) {
            out.push_back((*value)[++at] == 'n' ? '\n' : '\\');
        } else {
            out.push_back(c);
        }
    }
    return out;
}

void set_string(std::string_view key, std::string_view value) {
    std::lock_guard lock(profile_mutex);
    std::string clean;
    clean.reserve(value.size());
    for (const char c : value) {
        if (c == '\n') {
            clean += "\\n";
        } else if (c == '\\') {
            clean += "\\\\";
        } else if (c != '\r') {
            clean.push_back(c);
        }
    }
    set_value(key, std::move(clean));
}

std::vector<std::string> keys(std::string_view prefix) {
    std::lock_guard lock(profile_mutex);
    std::vector<std::string> out;
    for (auto it = profile().lower_bound(prefix); it != profile().end() && it->first.starts_with(prefix); ++it) {
        out.push_back(it->first);
    }
    return out;
}

void erase(std::string_view key) {
    std::lock_guard lock(profile_mutex);
    const auto found = profile().find(key);
    if (found != profile().end()) {
        profile().erase(found);
        save_profile();
    }
}

void copy(std::string_view from, std::string_view to) {
    std::lock_guard lock(profile_mutex);
    if (const auto* value = find_value(from)) {
        set_value(to, *value);
    }
}

void migrate_module_settings(std::string_view from, std::string_view to) {
    constexpr std::string_view saved_profiles = "profiles.data.";
    const auto old_prefix = std::string(from) + '.';
    std::lock_guard lock(profile_mutex);
    auto& values = profile();
    Values migrated;
    for (const auto& [key, value] : values) {
        std::size_t start = 0;
        if (key.starts_with(saved_profiles)) {
            const auto profile_end = key.find('.', saved_profiles.size());
            if (profile_end == std::string::npos) continue;
            start = profile_end + 1;
        }
        if (!std::string_view(key).substr(start).starts_with(old_prefix)) continue;
        std::string renamed = key;
        renamed.replace(start, from.size(), to);
        if (!values.contains(renamed)) {
            migrated.emplace(std::move(renamed), value);
        }
    }
    if (!migrated.empty()) {
        values.merge(migrated);
        save_profile();
    }
}

Batch::Batch() {
    std::lock_guard lock(profile_mutex);
    ++batch_depth;
}

Batch::~Batch() {
    std::lock_guard lock(profile_mutex);
    if (--batch_depth == 0 && batch_dirty) {
        batch_dirty = false;
        save_profile();
    }
}

}
