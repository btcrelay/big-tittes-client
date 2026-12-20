#include "rendering/ui/JavaFont.hpp"

#include "rendering/ui/JavaTabListData.hpp"

#include <algorithm>
#include <cstdint>

namespace bigtittes::rendering::ui::java_font {
namespace {

using java_tablist_data::Glyph;
using java_tablist_data::GlyphMap;

constexpr std::string_view kSection = "\xC2\xA7";

ImU32 color_code(char code, ImU32 base) {
    switch (code) {
    case '0':
        return IM_COL32(0x00, 0x00, 0x00, 0xFF);
    case '1':
        return IM_COL32(0x00, 0x00, 0xAA, 0xFF);
    case '2':
        return IM_COL32(0x00, 0xAA, 0x00, 0xFF);
    case '3':
        return IM_COL32(0x00, 0xAA, 0xAA, 0xFF);
    case '4':
        return IM_COL32(0xAA, 0x00, 0x00, 0xFF);
    case '5':
        return IM_COL32(0xAA, 0x00, 0xAA, 0xFF);
    case '6':
        return IM_COL32(0xFF, 0xAA, 0x00, 0xFF);
    case '7':
        return IM_COL32(0xAA, 0xAA, 0xAA, 0xFF);
    case '8':
        return IM_COL32(0x55, 0x55, 0x55, 0xFF);
    case '9':
        return IM_COL32(0x55, 0x55, 0xFF, 0xFF);
    case 'a':
        return IM_COL32(0x55, 0xFF, 0x55, 0xFF);
    case 'b':
        return IM_COL32(0x55, 0xFF, 0xFF, 0xFF);
    case 'c':
        return IM_COL32(0xFF, 0x55, 0x55, 0xFF);
    case 'd':
        return IM_COL32(0xFF, 0x55, 0xFF, 0xFF);
    case 'e':
        return IM_COL32(0xFF, 0xFF, 0x55, 0xFF);
    case 'f':
        return IM_COL32(0xFF, 0xFF, 0xFF, 0xFF);
    case 'r':
        return base;
    default:
        return 0;
    }
}

ImU32 with_alpha(ImU32 color, ImU32 source) {
    return (color & ~IM_COL32_A_MASK) | (source & IM_COL32_A_MASK);
}

ImU32 shadow_color(ImU32 color) {
    return ((color & 0xFCFCFCU) >> 2) | (color & IM_COL32_A_MASK);
}

char32_t next_codepoint(std::string_view text, std::size_t& index) {
    const auto first = static_cast<unsigned char>(text[index++]);
    if (first < 0x80) {
        return first;
    }

    int continuation_count = 0;
    char32_t value = 0;
    if ((first & 0xE0) == 0xC0) {
        continuation_count = 1;
        value = first & 0x1F;
    } else if ((first & 0xF0) == 0xE0) {
        continuation_count = 2;
        value = first & 0x0F;
    } else if ((first & 0xF8) == 0xF0) {
        continuation_count = 3;
        value = first & 0x07;
    } else {
        return U'?';
    }

    for (int count = 0; count < continuation_count; ++count) {
        if (index >= text.size()) {
            return U'?';
        }
        const auto next = static_cast<unsigned char>(text[index]);
        if ((next & 0xC0) != 0x80) {
            return U'?';
        }
        ++index;
        value = (value << 6) | (next & 0x3F);
    }
    return value;
}

const Glyph& glyph_for(char32_t codepoint) {
    const auto& map = java_tablist_data::glyph_map;
    const auto match = std::lower_bound(map.begin(), map.end(), codepoint, [](const GlyphMap& entry, char32_t value) {
        return entry.codepoint < value;
    });
    if (match != map.end() && match->codepoint == codepoint) {
        return java_tablist_data::glyphs[match->index];
    }
    const auto replacement = std::lower_bound(map.begin(), map.end(), U'?', [](const GlyphMap& entry, char32_t value) {
        return entry.codepoint < value;
    });
    return java_tablist_data::glyphs[replacement->index];
}

template <typename Callback>
void visit_glyphs(std::string_view text, ImU32 base, Callback&& callback) {
    ImU32 color = base;
    for (std::size_t index = 0; index < text.size();) {
        if (text.substr(index, kSection.size()) == kSection && index + kSection.size() < text.size()) {
            const char code = text[index + kSection.size()];
            const ImU32 next_color =
                color_code(code >= 'A' && code <= 'Z' ? static_cast<char>(code + ('a' - 'A')) : code, base);
            if (next_color != 0) {
                color = with_alpha(next_color, base);
            }
            index += kSection.size() + 1;
            continue;
        }
        const char32_t codepoint = next_codepoint(text, index);
        callback(glyph_for(codepoint), color);
    }
}

void draw_glyph(ImDrawList* draw, const Glyph& glyph, float pixel, ImVec2 at, ImU32 color) {
    for (int y = 0; y < 8; ++y) {
        const std::uint8_t row = glyph.rows[static_cast<std::size_t>(y)];
        for (int x = 0; x < 8;) {
            while (x < 8 && (row & (0x80U >> x)) == 0) {
                ++x;
            }
            const int first = x;
            while (x < 8 && (row & (0x80U >> x)) != 0) {
                ++x;
            }
            if (first != x) {
                draw->AddRectFilled({at.x + static_cast<float>(first) * pixel, at.y + static_cast<float>(y) * pixel},
                                    {at.x + static_cast<float>(x) * pixel, at.y + static_cast<float>(y + 1) * pixel},
                                    color);
            }
        }
    }
}

}

float width(float pixel, std::string_view text) {
    float result = 0.0F;
    visit_glyphs(text, IM_COL32_WHITE, [&](const Glyph& glyph, ImU32) {
        result += static_cast<float>(glyph.advance) * pixel;
    });
    return result;
}

void draw(ImDrawList* draw, float pixel, ImVec2 at, ImU32 base, std::string_view text, bool shadow) {
    ImVec2 cursor = at;
    if (shadow) {
        visit_glyphs(text, base, [&](const Glyph& glyph, ImU32 color) {
            draw_glyph(draw, glyph, pixel, {cursor.x + pixel, cursor.y + pixel}, shadow_color(color));
            cursor.x += static_cast<float>(glyph.advance) * pixel;
        });
    }

    cursor = at;
    visit_glyphs(text, base, [&](const Glyph& glyph, ImU32 color) {
        draw_glyph(draw, glyph, pixel, cursor, color);
        cursor.x += static_cast<float>(glyph.advance) * pixel;
    });
}

}
