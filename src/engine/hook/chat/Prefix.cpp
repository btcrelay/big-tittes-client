#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "engine/abi/Call.hpp"
#include "engine/abi/String.hpp"
#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/network/Chat.hpp"
#include "rendering/ui/Theme.hpp"

#include <imgui.h>

#include <chrono>
#include <cmath>
#include <optional>
#include <string_view>

namespace bigtittes::engine::hook::impl::chat_prefix {
namespace {

// § codes only give a line one colour per character run and nothing moves, so lines starting with our marker are
// drawn here instead: "BigTittes" one letter at a time in the gui accent (a moving gradient when the gui uses one),
// then the rest of the line after it
constexpr auto kPrefix = sdk::network::chat_prefix;
// the band runs start -> end -> start over twice the word, scrolling by this many word lengths a second
constexpr float kWaveSpeed = 0.5F;

// RectangleArea {x0, x1, y0, y1}, mce::Color {r, g, b, a}
struct Rect {
    float x0 = 0.0F;
    float x1 = 0.0F;
    float y0 = 0.0F;
    float y1 = 0.0F;
};

struct Color {
    float r = 1.0F;
    float g = 1.0F;
    float b = 1.0F;
    float a = 1.0F;
};

Detour hook;

#if defined(BIGTITTES_UI_DRAW_TEXT_VIEW)
struct TextView {
    const char* data;
    std::size_t length;
};

Detour view_hook;
#endif

float line_length(void* context, void* font, std::string_view text, float font_size) {
    using LineLength = float(BIGTITTES_GAME_CALL*)(void*, void*, const abi::String*, float, bool);
    std::uintptr_t table = 0;
    std::uintptr_t function = 0;
    if (!sdk::entity::read_bytes(reinterpret_cast<std::uintptr_t>(context), &table, sizeof(table)) || table == 0 ||
        !sdk::entity::read_bytes(table + layout::UIRenderContext::LineLengthSlot, &function, sizeof(function)) ||
        !memory::in_image(function)) {
        return 0.0F;
    }
    abi::String value = abi::make_string(text);
    const float length = reinterpret_cast<LineLength>(function)(context, font, &value, font_size, false);
    abi::release(value);
    return length;
}

// drawText takes the string by move, so every call gets a fresh one
void draw(void* context, void* font, const Rect& rect, std::string_view text, const Color& color, float alpha,
          int alignment, const float* measure, const void* caret) {
    abi::String value = abi::make_string(text);
    hook.call<void>(context, font, &rect, &value, &color, alpha, alignment, measure, caret);
    abi::release(value);
}

// like the gui, the word spans the whole accent from start to end; the band then scrolls so it keeps moving
Color wave(std::size_t letter) {
    // wrapped in double first: seconds since boot as a float can't hold a per-letter step and every letter ends up
    // equal
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const auto scroll = static_cast<float>(std::fmod(seconds * kWaveSpeed * 0.5, 1.0));
    const float position = static_cast<float>(letter) / static_cast<float>(kPrefix.size() - 1) * 0.5F - scroll;
    const float cycle = position - std::floor(position);
    const float t = 1.0F - std::abs(cycle * 2.0F - 1.0F);
    const ImVec4 color = ImGui::ColorConvertU32ToFloat4(rendering::ui::theme::accent_at(t));
    return {color.x, color.y, color.z, 1.0F};
}

std::optional<std::string_view> reply_body(std::string_view line) {
    constexpr auto marker = sdk::network::chat_marker;
    if (line.starts_with(marker)) {
        line.remove_prefix(marker.size());
        // These lines can still be in the chat history after a reload.
        if (line.starts_with(" "))
            return line;
    }
    if (!line.starts_with(kPrefix))
        return std::nullopt;
    line.remove_prefix(kPrefix.size());
    if (!line.starts_with(sdk::network::chat_separator))
        return std::nullopt;
    return line;
}

bool draw_reply(void* context, void* font, const Rect* rect, std::string_view line, const Color* color, float alpha,
                int alignment, const float* measure, const void* caret) {
    const auto body = reply_body(line);
    if (!hook || font == nullptr || rect == nullptr || color == nullptr || measure == nullptr || !body)
        return false;
    const float font_size = measure[0];
    const float prefix_width = line_length(context, font, kPrefix, font_size);
    if (!(prefix_width > 0.0F) || !std::isfinite(prefix_width))
        return false;
    Rect cursor = *rect;
    for (std::size_t letter = 0; letter < kPrefix.size(); ++letter) {
        if (letter != 0)
            cursor.x0 = rect->x0 + line_length(context, font, kPrefix.substr(0, letter), font_size);
        draw(context, font, cursor, kPrefix.substr(letter, 1), wave(letter), alpha, alignment, measure, caret);
    }
    cursor.x0 = rect->x0 + prefix_width;
    draw(context, font, cursor, *body, *color, alpha, alignment, measure, caret);
    return true;
}

void on_draw(void* context, void* font, const Rect* rect, abi::String* text, const Color* color, float alpha,
             int alignment, const float* measure, const void* caret) {
    const std::string line = text == nullptr ? std::string() : abi::to_string(*text);
    if (!draw_reply(context, font, rect, line, color, alpha, alignment, measure, caret))
        hook.call<void>(context, font, rect, text, color, alpha, alignment, measure, caret);
}

#if defined(BIGTITTES_UI_DRAW_TEXT_VIEW)
void on_draw_view(void* context, void* font, const Rect* rect, const TextView* text, const Color* color,
                  float alpha, int alignment, const float* measure, const void* caret) {
    if (text == nullptr || text->data == nullptr ||
        !draw_reply(context, font, rect, {text->data, text->length}, color, alpha, alignment, measure, caret)) {
        view_hook.call<void>(context, font, rect, text, color, alpha, alignment, measure, caret);
    }
}
#endif

void install() {
    if (!hook) {
        hook.attach(memory::resolve<void>(offsets::UIRenderContext::DrawText), reinterpret_cast<void*>(&on_draw));
    }
#if defined(BIGTITTES_UI_DRAW_TEXT_VIEW)
    if (hook && !view_hook)
        view_hook.attach(memory::resolve<void>(offsets::UIRenderContext::DrawTextView),
                         reinterpret_cast<void*>(&on_draw_view));
#endif
}

void remove() {
#if defined(BIGTITTES_UI_DRAW_TEXT_VIEW)
    view_hook.detach();
#endif
    hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}
