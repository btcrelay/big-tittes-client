#include "rendering/ui/Canvas.hpp"

#include <imgui_internal.h>
#include "rendering/ui/Preferences.hpp"

#include "rendering/ui/Assets.hpp"
#include "rendering/ui/Icons.hpp"
#include "rendering/ui/Theme.hpp"

#include <algorithm>
#include <vector>
#include <cfloat>

namespace bigtittes::rendering::ui::canvas {
namespace {

float current_unit = 1.0F;
bool shadows = true;
ImFont* regular = nullptr;
ImFont* bold = nullptr;

const assets::Asset* find_font(std::string_view name) {
    for (const auto& asset : assets::fonts()) {
        if (asset.name == name) {
            return &asset;
        }
    }
    return nullptr;
}

ImFont* add_font(ImFontAtlas* atlas, std::string_view name, const assets::Asset* cjk) {
    constexpr float base_size = 16.0F;
    const assets::Asset* face = find_font(name);
    if (face == nullptr) {
        return nullptr;
    }

    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;
    config.PixelSnapH = true;
    ImFont* font = atlas->AddFontFromMemoryTTF(const_cast<unsigned char*>(face->data.data()),
                                               static_cast<int>(face->data.size()), base_size, &config);

    if (font != nullptr && cjk != nullptr) {
        ImFontConfig merge;
        merge.MergeMode = true;
        merge.FontDataOwnedByAtlas = false;
        atlas->AddFontFromMemoryTTF(const_cast<unsigned char*>(cjk->data.data()), static_cast<int>(cjk->data.size()),
                                    base_size * 0.85F, &merge);
    }
    return font;
}

}

void load_fonts(ImFontAtlas* atlas) {
    const assets::Asset* cjk = find_font("noto");
    regular = add_font(atlas, "bigtittessans", cjk);
    bold = add_font(atlas, "bigtittessans-semibold", cjk);
    if (regular == nullptr) {
        regular = atlas->AddFontDefault();
    }
    if (bold == nullptr) {
        bold = regular;
    }
}

void set_unit(float unit) {
    current_unit = unit;
}

void set_shadows(bool enabled) {
    shadows = enabled;
}

bool touch_screen() {
    return (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_IsTouchScreen) != 0;
}

float unit_for(bool interactive) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    float result = std::clamp(display.y / 380.0F, 0.8F, 4.0F);
    if (interactive && touch_screen()) {
        // a phone in landscape is ~390pt tall, which leaves desktop sizes too small for fingers. the boost stops where
        // the 400x240 legit window would no longer fit
        constexpr float kTouchBoost = 1.45F;
        result = std::clamp(std::min({result * kTouchBoost, display.x / 420.0F, display.y / 250.0F}), 0.8F, 4.0F);
    }
    return result;
}

void fit_to_display(bool interactive) {
    // imgui only picks the screen's pixel density for a pushed font; ours are drawn straight into draw lists, so on a
    // retina screen glyphs were baked at 1x and stretched
    const float density = std::max(1.0F, ImGui::GetIO().DisplayFramebufferScale.x);
    for (ImFont* face : {regular, bold}) {
        if (face != nullptr) {
            face->CurrentRasterizerDensity = density;
        }
    }
    current_unit = unit_for(interactive);
}
float unit() {
    return current_unit;
}

float approach(float current, float target, float seconds) {
    const float step = ImGui::GetIO().DeltaTime / seconds;
    return current < target ? std::min(target, current + step) : std::max(target, current - step);
}

float font_size(float scale) {
    return u(9.6F * scale);
}

ImFont* font(Font font) {
    return font == Font::bold ? bold : regular;
}

float text_width(Font face, float scale, std::string_view value) {
    return font(face)->CalcTextSizeA(font_size(scale), FLT_MAX, 0.0F, value.data(), value.data() + value.size()).x;
}

void text(ImDrawList* draw, Font face, float scale, ImVec2 position, ImU32 tint, std::string_view value) {
    draw->AddText(font(face), font_size(scale), position, tint, value.data(), value.data() + value.size());
}

void text_mid(ImDrawList* draw, Font face, float scale, float x, float mid, ImU32 tint, std::string_view value) {
    text(draw, face, scale, {x, mid - font_size(scale) * 0.5F}, tint, value);
}

ImVec2 image_size(std::string_view name, float w, float h) {
    icons::Icon icon;
    if (w == h && icons::find(name, icon) && icon.height > 0.0F) {
        w *= icon.width / icon.height;
    }
    return {u(w), u(h)};
}

void image(ImDrawList* draw, std::string_view name, ImVec2 min, float w, float h, ImU32 tint) {
    const ImVec2 size = image_size(name, w, h);
    icons::Icon icon;
    if (!icons::find(name, icon, size.y)) {
        return;
    }
    draw->AddImage(ImGui::GetIO().Fonts->TexRef, min, {min.x + size.x, min.y + size.y}, icon.uv0, icon.uv1, tint);
}

void image_centered(ImDrawList* draw, std::string_view name, ImVec2 center, float w, float h, ImU32 tint) {
    const ImVec2 size = image_size(name, w, h);
    image(draw, name, {center.x - size.x * 0.5F, center.y - size.y * 0.5F}, w, h, tint);
}

void image_scaled(ImDrawList* draw, std::string_view name, ImVec2 min, float divisor, ImU32 tint) {
    icons::Icon icon;
    if (icons::find(name, icon)) {
        image(draw, name, min, icon.width / divisor, icon.height / divisor + 0.0001F, tint);
    }
}

ImVec2 scaled_size(std::string_view name, float divisor) {
    icons::Icon icon;
    if (!icons::find(name, icon)) {
        return {};
    }
    return {u(icon.width / divisor), u(icon.height / divisor)};
}

bool button(const char* id, ImVec2 min, ImVec2 size, bool* right_clicked) {
    ImGui::SetCursorScreenPos(min);
    const bool clicked = ImGui::InvisibleButton(id, {std::max(size.x, 1.0F), std::max(size.y, 1.0F)},
                                                ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    if (right_clicked != nullptr) {
        *right_clicked = clicked && ImGui::IsMouseReleased(ImGuiMouseButton_Right);
    }
    return clicked && ImGui::IsMouseReleased(ImGuiMouseButton_Left);
}

void frame_body(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 fill, float radius) {
    for (int ring = 4; shadows && ring >= 1; --ring) {
        const float spread = u(2.0F * static_cast<float>(ring));
        draw->AddRectFilled({min.x - spread, min.y - spread}, {max.x + spread, max.y + spread},
                            theme::rgb(0, 0, 0, 152 / (ring * 4)), u(radius) + spread);
    }
    draw->AddRectFilled(min, max, fill, u(radius));
    draw->AddRect({min.x - u(0.5F), min.y - u(0.5F)}, {max.x + u(0.5F), max.y - u(0.5F)}, theme::l, u(2.1F), 0,
                  u(1.0F));
}

void tooltip(std::string_view value) {
    if (!preferences::get().show_tooltips || value.empty() ||
        !ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
        return;
    }
    // touch has no hover: a tooltip needs a still long-press, and that press no longer counts as a tap
    constexpr float kLongPress = 0.45F;
    const bool touch = touch_screen();
    if (touch) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) ||
            ImGui::GetIO().MouseDownDuration[ImGuiMouseButton_Left] < kLongPress ||
            ImGui::IsMouseDragging(ImGuiMouseButton_Left, u(6))) {
            return;
        }
        ImGui::ClearActiveID();
    }
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    constexpr float scale = 0.8F;
    std::vector<std::string_view> lines;
    for (std::size_t start = 0; start <= value.size();) {
        const std::size_t end = std::min(value.find('\n', start), value.size());
        lines.push_back(value.substr(start, end - start));
        start = end + 1;
    }
    float widest = 0.0F;
    for (const auto line : lines) {
        widest = std::max(widest, text_width(Font::regular, scale, line));
    }
    const float line_height = font_size(scale) + u(1);
    const ImVec2 size(widest + u(8), line_height * static_cast<float>(lines.size()) + u(5));
    ImVec2 min(mouse.x + u(8), mouse.y + u(8));
    if (touch) {
        // above the finger, which would cover anything drawn under it
        min = {mouse.x - size.x * 0.5F, mouse.y - size.y - u(24)};
        if (min.y < u(2)) {
            min.y = mouse.y + u(24);
        }
    }
    min.x = std::clamp(min.x, u(2), std::max(u(2), display.x - size.x - u(2)));
    min.y = std::min(min.y, display.y - size.y - u(2));
    const ImVec2 max(min.x + size.x, min.y + size.y);
    draw->AddRectFilled(min, max, theme::i, u(2));
    draw->AddRect(min, max, theme::l, u(2), 0, u(0.5F));
    float line_y = min.y + u(2.5F) + line_height * 0.5F;
    for (const auto line : lines) {
        text_mid(draw, Font::regular, scale, min.x + u(4), line_y, theme::A, line);
        line_y += line_height;
    }
}

ImVec2 logo(ImDrawList* draw, ImVec2 min, float height) {
    const float word_w = height * 720.0F / 101.0F;
    const ImVec2 word = image_size("bigtittes_word", word_w, height);
    const int start = draw->VtxBuffer.Size;
    image(draw, "bigtittes_word", min, word_w, height, theme::accent().start);
    theme::shade_accent(draw, start, min.x, min.x + word.x);

    const float badge_h = height * 0.78F;
    const float badge_w = badge_h * 120.0F / 69.0F;
    const ImVec2 badge_min(min.x + word.x + u(height * 0.35F), min.y + (word.y - u(badge_h)) * 0.5F);
    image(draw, "bigtittes_badge", badge_min, badge_w, badge_h, theme::accent_at(1.0F));
    return {badge_min.x + image_size("bigtittes_badge", badge_w, badge_h).x - min.x, word.y};
}

}
