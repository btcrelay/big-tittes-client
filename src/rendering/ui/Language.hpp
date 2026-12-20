#pragma once

#include <string_view>

namespace bigtittes::rendering::ui::language {

void load();
[[nodiscard]] std::string_view tr(std::string_view english);

}
