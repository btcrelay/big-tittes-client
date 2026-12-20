#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::platform::config {

[[nodiscard]] bool get_bool(std::string_view key, bool fallback);
void set_bool(std::string_view key, bool value);
[[nodiscard]] double get_number(std::string_view key, double fallback);
void set_number(std::string_view key, double value);
[[nodiscard]] int get_integer(std::string_view key, int fallback);
[[nodiscard]] std::array<float, 4> get_color(std::string_view key, const std::array<float, 4>& fallback);
void set_color(std::string_view key, const std::array<float, 4>& value);
[[nodiscard]] std::string get_string(std::string_view key, std::string_view fallback);
void set_string(std::string_view key, std::string_view value);

// every stored key under prefix, levels joined with dots like the getters take them
[[nodiscard]] std::vector<std::string> keys(std::string_view prefix);
void erase(std::string_view key);
void copy(std::string_view from, std::string_view to);
void migrate_module_settings(std::string_view from, std::string_view to);

// holds disk writes until the outermost batch ends; a profile switch rewrites hundreds of keys at once
class Batch {
public:
    Batch();
    ~Batch();
    Batch(const Batch&) = delete;
    Batch& operator=(const Batch&) = delete;
};

}
