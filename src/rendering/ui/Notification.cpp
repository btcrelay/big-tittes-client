#include "rendering/ui/Notification.hpp"

#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/Preferences.hpp"
#include "rendering/ui/Theme.hpp"

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <mutex>
#include <vector>

namespace bigtittes::rendering::ui::notification {
namespace {

using namespace canvas;
using Clock = std::chrono::steady_clock;

constexpr std::size_t kCapacity = 20;
constexpr float kTextScale = 0.9F;
constexpr float kWrapWidth = 100.0F;
constexpr float kIconMargin = 18.0F;

struct Entry {
    Kind kind;
    std::string title;
    std::string text;
    std::vector<std::string> lines;
    float seconds;
    double width = 0.0;
    double height = 0.0;
    double current_x = 0.0;
    double current_y = 0.0;
    double target_x = 0.0;
    double target_y = 0.0;
    bool laid_out = false;
    bool started = false;
    Clock::time_point expires_at;
};

std::mutex pending_mutex;
std::vector<Entry> pending;
std::deque<Entry> entries;
Clock::time_point last_render;

ImU32 color_of(Kind kind) {
    switch (kind) {
    case Kind::warning:
        return theme::rgb(236, 129, 44);
    case Kind::alert:
        return theme::rgb(250, 50, 56);
    default:
        return theme::accent().start;
    }
}

const char* icon_of(Kind kind) {
    switch (kind) {
    case Kind::warning:
        return "noti_warning";
    case Kind::alert:
        return "noti_alert";
    case Kind::friend_request:
        return "noti_friend_request";
    default:
        return "noti_info";
    }
}

float width_of(Font face, std::string_view value) {
    return text_width(face, kTextScale, value) / unit();
}

std::vector<std::string> wrap(const std::string& value) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t cursor = 0;
    while (cursor <= value.size()) {
        const std::size_t space = std::min(value.find(' ', cursor), value.size());
        const std::string word = value.substr(cursor, space - cursor);
        const std::string candidate = line.empty() ? word : line + ' ' + word;
        if (!line.empty() && width_of(Font::regular, candidate) > kWrapWidth) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        cursor = space + 1;
    }
    if (!line.empty()) {
        lines.push_back(line);
    }
    return lines;
}

float line_height() {
    return font_size(kTextScale) / unit();
}

void layout(Entry& entry) {
    entry.lines = wrap(entry.text);
    double text_width = 0.0;
    for (const auto& line : entry.lines) {
        text_width = std::max<double>(text_width, width_of(Font::regular, line));
    }
    const double content_height =
        entry.lines.empty() ? 0.0 : line_height() * static_cast<double>(entry.lines.size()) + 4.0;
    const double content_width = std::max<double>(width_of(Font::bold, entry.title) + 2.0, text_width + 4.0);
    entry.width = std::max(100.0 + kIconMargin, content_width) + kIconMargin;
    entry.height = 25.0 + content_height;
    entry.laid_out = true;
}

void enqueue(Entry entry) {
    layout(entry);
    double initial_y = entry.height + 16.0;
    for (const auto& queued : entries) {
        initial_y += queued.height + 2.0;
    }
    entry.current_y = -initial_y;
    entry.current_x = 0.0;
    entry.target_x = -entry.width;
    if (entries.size() == kCapacity) {
        entries.pop_front();
    }
    entries.push_back(std::move(entry));
}

double interpolate_toward(double target, double current, double elapsed_ms, double max_step) {
    if (target == current) {
        return target;
    }
    const double step = std::max(max_step * std::max(1.0, elapsed_ms) / 16.666666666666668, 0.1);
    return current + std::clamp(target - current, -step, step);
}

void draw_image(ImDrawList* draw, const char* name, float x, float y, float size, ImU32 tint, bool shadow) {
    if (shadow) {
        image(draw, name, {u(x + 0.5F), u(y + 0.5F)}, size, size, theme::rgb(0, 0, 0, 150));
    }
    image(draw, name, {u(x), u(y)}, size, size, tint);
}

void dismiss(Entry& entry) {
    entry.target_x = 5.0;
}

void render_entry(ImDrawList* draw, Entry& entry, double screen_w, double screen_h) {
    const auto now = Clock::now();
    if (!entry.started) {
        entry.started = true;
        entry.expires_at =
            now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(entry.seconds));
    }

    const float x = static_cast<float>(entry.current_x + 3.0 + screen_w);
    const float y = static_cast<float>(entry.current_y + screen_h);
    const float width = static_cast<float>(entry.width);
    const float height = static_cast<float>(entry.height);
    const ImVec2 min(u(x), u(y));
    const ImVec2 max(u(x + width), u(y + height));
    const bool hovered = ImGui::IsMouseHoveringRect(min, max, false);
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        dismiss(entry);
    }

    for (int ring = 3; ring >= 1; --ring) {
        const float spread = u(static_cast<float>(ring));
        draw->AddRectFilled({min.x - spread, min.y - spread}, {max.x + spread, max.y + spread},
                            theme::rgb(0, 0, 0, 60 / (ring * 2)), u(3) + spread);
    }
    draw->AddRectFilled(min, max, hovered ? theme::rgb(0, 0, 0, 200) : theme::rgb(0, 0, 0, 173), u(3));
    draw->AddRect(min, max, hovered ? theme::rgb(60, 60, 60) : theme::rgb(48, 48, 48), u(3), 0,
                  std::max(1.0F, u(0.5F)));

    const bool accented = entry.kind != Kind::warning && entry.kind != Kind::alert;
    image(draw, icon_of(entry.kind), {u(x - 3.5F), u(y - 5.5F)}, 32.0F, 32.0F, theme::rgb(0, 0, 0, 150));
    const int icon_start = draw->VtxBuffer.Size;
    draw_image(draw, icon_of(entry.kind), x - 4.0F, y - 6.0F, 32.0F, accented ? theme::accent().start : theme::white,
               false);
    if (accented) {
        theme::shade_accent(draw, icon_start, u(x - 4.0F), u(x + 28.0F));
    }
    if (entry.kind == Kind::alert) {
        draw_image(draw, "noti_alert_large", x - 2.0F, y, 32.0F * 0.65F, theme::white, false);
    }

    const ImU32 color = color_of(entry.kind);
    text(draw, Font::bold, kTextScale, {u(x + 23.0F), u(y + 8.0F)}, entry.kind == Kind::alert ? color : theme::A,
         entry.title);
    float line_y = y + 21.0F;
    for (const auto& line : entry.lines) {
        text(draw, Font::regular, kTextScale, {u(x + 23.0F), u(line_y)}, theme::Z, line);
        line_y += line_height();
    }

    const double remaining = std::clamp(
        std::chrono::duration<double>(entry.expires_at - now).count() / static_cast<double>(entry.seconds), 0.0, 1.0);
    if (remaining > 0.0) {
        const int bar_start = draw->VtxBuffer.Size;
        draw->AddRectFilled({u(x + 1.0F), u(y + height - 1.5F)},
                            {u(x + 1.0F + static_cast<float>(width * remaining - 1.0)), u(y + height - 1.0F)}, color);
        if (accented) {
            theme::shade_accent(draw, bar_start, u(x + 1.0F), u(x + width));
        }
    } else {
        dismiss(entry);
    }
}

}

void push(Kind kind, std::string title, std::string text, float seconds) {
    if (!preferences::get().notifications) {
        return;
    }
    std::lock_guard lock(pending_mutex);
    pending.push_back({kind, std::move(title), std::move(text), {}, seconds});
}

void render() {
    fit_to_display(true);
    {
        std::lock_guard lock(pending_mutex);
        for (auto& entry : pending) {
            enqueue(std::move(entry));
        }
        pending.clear();
    }

    const auto now = Clock::now();
    const double elapsed_ms = last_render.time_since_epoch().count() == 0
        ? 16.0
        : std::chrono::duration<double, std::milli>(now - last_render).count();
    last_render = now;
    if (entries.empty()) {
        return;
    }

    theme::sync();
    const ImGuiIO& io = ImGui::GetIO();
    const double screen_w = io.DisplaySize.x / unit();
    const double screen_h = io.DisplaySize.y / unit();
    ImDrawList* draw = ImGui::GetForegroundDrawList();

    double next_target_y = -14.0;
    for (auto& entry : entries) {
        next_target_y -= entry.height + 2.0;
        entry.target_y = next_target_y;
        const double step_x = std::floor(std::abs(entry.target_x - entry.current_x) * 0.3);
        const double step_y = std::floor(std::abs(entry.target_y - entry.current_y) * 0.3);
        entry.current_x = interpolate_toward(entry.target_x, entry.current_x, elapsed_ms, step_x);
        entry.current_y = interpolate_toward(entry.target_y, entry.current_y, elapsed_ms, step_y);
        render_entry(draw, entry, screen_w, screen_h);
    }
    std::erase_if(entries, [](const Entry& entry) {
        return entry.current_x >= 1.0;
    });
}

}
