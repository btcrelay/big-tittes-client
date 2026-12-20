#include "rendering/ui/FormattedText.hpp"

#include "rendering/ui/Canvas.hpp"

#include <cfloat>

namespace bigtittes::rendering::ui::formatted {
namespace {

constexpr std::string_view kSection = "\xC2\xA7";

ImU32 code_color(char code, ImU32 base) {
    switch (code) {
    case '0':
        return IM_COL32(0x00, 0x00, 0x00, 255);
    case '1':
        return IM_COL32(0x00, 0x00, 0xAA, 255);
    case '2':
        return IM_COL32(0x00, 0xAA, 0x00, 255);
    case '3':
        return IM_COL32(0x00, 0xAA, 0xAA, 255);
    case '4':
        return IM_COL32(0xAA, 0x00, 0x00, 255);
    case '5':
        return IM_COL32(0xAA, 0x00, 0xAA, 255);
    case '6':
        return IM_COL32(0xFF, 0xAA, 0x00, 255);
    case '7':
        return IM_COL32(0xAA, 0xAA, 0xAA, 255);
    case '8':
        return IM_COL32(0x55, 0x55, 0x55, 255);
    case '9':
        return IM_COL32(0x55, 0x55, 0xFF, 255);
    case 'a':
        return IM_COL32(0x55, 0xFF, 0x55, 255);
    case 'b':
        return IM_COL32(0x55, 0xFF, 0xFF, 255);
    case 'c':
        return IM_COL32(0xFF, 0x55, 0x55, 255);
    case 'd':
        return IM_COL32(0xFF, 0x55, 0xFF, 255);
    case 'e':
        return IM_COL32(0xFF, 0xFF, 0x55, 255);
    case 'f':
        return IM_COL32(0xFF, 0xFF, 0xFF, 255);
    case 'r':
        return base;
    default:
        return 0;
    }
}

ImU32 with_alpha_of(ImU32 color, ImU32 alpha_from) {
    return (color & ~IM_COL32_A_MASK) | (alpha_from & IM_COL32_A_MASK);
}

// imgui bakes glyphs per pixel size, so text that follows distance would bake new ones every frame. it's laid out
// at one of a few fixed sizes and its vertices scaled to the size asked for
float baked_size(float size) {
    return size <= 16.0F ? 16.0F : size <= 32.0F ? 32.0F : 64.0F;
}

void scale_vertices(ImDrawList* draw, int first, ImVec2 pivot, float factor) {
    for (int index = first; index < draw->VtxBuffer.Size; ++index) {
        ImVec2& pos = draw->VtxBuffer[index].pos;
        pos = {pivot.x + (pos.x - pivot.x) * factor, pivot.y + (pos.y - pivot.y) * factor};
    }
}

// the game's shadow: the same colour at a quarter brightness
ImU32 shadow_of(ImU32 color) {
    const ImU32 r = ((color >> IM_COL32_R_SHIFT) & 0xFF) / 4;
    const ImU32 g = ((color >> IM_COL32_G_SHIFT) & 0xFF) / 4;
    const ImU32 b = ((color >> IM_COL32_B_SHIFT) & 0xFF) / 4;
    return IM_COL32(r, g, b, (color >> IM_COL32_A_SHIFT) & 0xFF);
}

}

struct CapitalMetrics {
    float top = 0.0F;
    float height = 1.0F;
};

// where an 'H' sits in an imgui line at the baked size
CapitalMetrics capital_metrics(float baked) {
    ImFontBaked* metrics = canvas::font(canvas::Font::regular)->GetFontBaked(baked);
    const ImFontGlyph* glyph = metrics != nullptr ? metrics->FindGlyph('H') : nullptr;
    if (glyph == nullptr || glyph->Y1 <= glyph->Y0) {
        return {baked * 0.2F, baked * 0.7F};
    }
    return {glyph->Y0, glyph->Y1 - glyph->Y0};
}

// the game's capitals are 7 of its 9 line pixels
constexpr float kGameCapital = 7.0F;

std::string strip(std::string_view text) {
    std::string out;
    for (std::size_t at = 0; at < text.size(); ++at) {
        if (text.substr(at, kSection.size()) == kSection) {
            at += kSection.size();
            continue;
        }
        out += text[at];
    }
    return out;
}

float width(float size, std::string_view text) {
    const std::string plain = strip(text);
    const float baked = baked_size(size);
    return canvas::font(canvas::Font::regular)
               ->CalcTextSizeA(baked, FLT_MAX, 0.0F, plain.data(), plain.data() + plain.size())
               .x *
        size / baked;
}

void draw(ImDrawList* draw, float size, ImVec2 at, ImU32 base, std::string_view text, bool shadow) {
    ImFont* font = canvas::font(canvas::Font::regular);
    const ImVec2 pivot = at;
    const float wanted = size;
    size = baked_size(wanted);
    const int first = draw->VtxBuffer.Size;
    const float offset = size / 9.0F;
    ImU32 color = base;
    std::string run;
    const auto flush = [&] {
        if (run.empty()) {
            return;
        }
        if (shadow) {
            draw->AddText(font, size, {at.x + offset, at.y + offset}, shadow_of(color), run.data(),
                          run.data() + run.size());
        }
        draw->AddText(font, size, at, color, run.data(), run.data() + run.size());
        at.x += font->CalcTextSizeA(size, FLT_MAX, 0.0F, run.data(), run.data() + run.size()).x;
        run.clear();
    };
    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text.substr(index, kSection.size()) == kSection && index + kSection.size() < text.size()) {
            flush();
            if (const ImU32 code = code_color(text[index + kSection.size()], base); code != 0) {
                color = with_alpha_of(code, base);
            }
            index += kSection.size();
            continue;
        }
        run += text[index];
    }
    flush();
    scale_vertices(draw, first, pivot, wanted / size);
}

}

namespace bigtittes::rendering::ui::formatted {

float game_width(float pixel, std::string_view text) {
    const float baked = baked_size(9.0F * pixel);
    const float factor = kGameCapital * pixel / capital_metrics(baked).height;
    return width(baked, text) * factor;
}

void game_draw(ImDrawList* draw, float pixel, ImVec2 at, ImU32 base, std::string_view text, bool shadow) {
    const float baked = baked_size(9.0F * pixel);
    const CapitalMetrics metrics = capital_metrics(baked);
    const float factor = kGameCapital * pixel / metrics.height;
    const float size = baked * factor;
    // the line box starts above the capitals by their top offset, scaled the same way
    formatted::draw(draw, size, {at.x, at.y - metrics.top * factor}, base, text, shadow);
}

}
