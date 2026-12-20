#pragma once

#include <span>
#include <string_view>

namespace bigtittes::rendering::ui::assets {

struct Asset {
    std::string_view name;
    std::span<const unsigned char> data;
};

[[nodiscard]] std::span<const Asset> icons();
[[nodiscard]] std::span<const Asset> fonts();
[[nodiscard]] std::span<const Asset> languages();

}
