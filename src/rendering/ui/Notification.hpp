#pragma once

#include <string>

namespace bigtittes::rendering::ui::notification {

enum class Kind {
    toggle,
    info,
    warning,
    alert,
    friend_request,
};

void push(Kind kind, std::string title, std::string text, float seconds = 3.0F);
void render();

}
