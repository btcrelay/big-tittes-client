#pragma once

#include <ctime>

namespace bigtittes::platform::time {

[[nodiscard]] std::tm local(std::time_t stamp);

}
