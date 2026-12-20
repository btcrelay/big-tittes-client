#include "modules/visual/shulkerPreview/ShulkerPreview.hpp"

#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/GameIcons.hpp"
#include "rendering/world/View.hpp"


#include <algorithm>
#include <string>
#include <utility>

namespace bigtittes::client::feature::impl::visual {
namespace {
namespace canvas = rendering::ui::canvas;
namespace icons = rendering::ui::game_icons;
constexpr std::size_t kMaxEntries = 128;

struct Color {
    unsigned char r, g, b;
};

Color shulker_color(std::string_view name) {
    struct NamedColor { std::string_view name; Color color; };
    // Shared dye palette, rather than separately guessed shades for each box.
    static constexpr NamedColor colors[]{
        {"white_shulker_box", {240, 240, 240}}, {"orange_shulker_box", {249, 128, 29}},
        {"magenta_shulker_box", {199, 78, 189}}, {"light_blue_shulker_box", {58, 179, 218}},
        {"yellow_shulker_box", {254, 216, 61}}, {"lime_shulker_box", {128, 199, 31}},
        {"pink_shulker_box", {243, 139, 170}}, {"gray_shulker_box", {71, 79, 82}},
        {"light_gray_shulker_box", {157, 157, 151}}, {"cyan_shulker_box", {22, 156, 156}},
        {"purple_shulker_box", {137, 50, 184}}, {"blue_shulker_box", {60, 68, 170}},
        {"brown_shulker_box", {131, 84, 50}}, {"green_shulker_box", {94, 124, 22}},
        {"red_shulker_box", {176, 46, 38}}, {"black_shulker_box", {29, 29, 33}},
    };
    for (const auto& item : colors) if (item.name == name) return item.color;
    return {143, 101, 143};
}
}

// BlockType names use legacy camelCase even when the network identifier uses snake_case.
std::string shulker_block_name(std::string_view name) {
    if (name == "shulker_box" || name.ends_with("_shulker_box")) return std::string(name);
    if (!name.starts_with("shulkerBox")) return {};
    name.remove_prefix(10);
    static constexpr std::pair<std::string_view, std::string_view> colors[]{
        {"White", "white"}, {"Orange", "orange"}, {"Magenta", "magenta"}, {"LightBlue", "light_blue"},
        {"Yellow", "yellow"}, {"Lime", "lime"}, {"Pink", "pink"}, {"Gray", "gray"},
        {"Silver", "light_gray"}, {"LightGray", "light_gray"}, {"Cyan", "cyan"}, {"Purple", "purple"},
        {"Blue", "blue"}, {"Brown", "brown"}, {"Green", "green"}, {"Red", "red"}, {"Black", "black"}
    };
    if (name.empty() || name == "Undyed") return "undyed_shulker_box";
    for (const auto& [legacy, color] : colors) if (name == legacy) return std::string(color) + "_shulker_box";
    return {};
}

ShulkerPreview::ShulkerPreview()
    : Base("visual.shulkerpreview", "Shulker Preview", Category::visual) {
    describe("Shows the last contents of an opened shulker when you look at it");
}

void ShulkerPreview::remember(std::uintptr_t world, Position position, Items items) {
    if (world == 0) return;
    std::lock_guard lock(mutex_);
    if (world_ != world) {
        entries_.clear();
        has_target_ = false;
        world_ = world;
    }
    auto found = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& entry) { return entry.position == position; });
    if (found != entries_.end()) {
        found->items = std::move(items);
    } else {
        if (entries_.size() == kMaxEntries) entries_.erase(entries_.begin());
        entries_.push_back({position, std::move(items)});
    }
}

void ShulkerPreview::target(std::uintptr_t world, const Position* position, std::string_view block_name) {
    std::lock_guard lock(mutex_);
    if (world_ != world) {
        entries_.clear();
        world_ = world;
    }
    has_target_ = position != nullptr && world != 0;
    if (has_target_) {
        target_ = *position;
        target_block_ = block_name;
    } else {
        target_block_.clear();
    }
}

void ShulkerPreview::on_disable() {
    std::lock_guard lock(mutex_);
    entries_.clear();
    world_ = 0;
    has_target_ = false;
}

void ShulkerPreview::render() {
    if (!rendering::world::ready() || !rendering::is_game_cursor_locked()) return;
    Entry entry{};
    std::string block_name;
    {
        std::lock_guard lock(mutex_);
        if (!has_target_) return;
        const auto found = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& item) { return item.position == target_; });
        if (found == entries_.end()) return;
        entry = *found;
        block_name = target_block_;
    }
    const float point[]{static_cast<float>(entry.position[0]) + 0.5F,
                        static_cast<float>(entry.position[1]) + 1.15F,
                        static_cast<float>(entry.position[2]) + 0.5F};
    ImVec2 anchor;
    if (!rendering::world::project(point, anchor)) return;
    const float scale = canvas::unit();
    const float cell = 18.0F * scale;
    const float width = 9.0F * cell + 8.0F * scale;
    const float height = 3.0F * cell + 17.0F * scale;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const ImVec2 start{std::clamp(anchor.x - width * 0.5F, 0.0F, std::max(0.0F, display.x - width)),
                       std::clamp(anchor.y - height - 4.0F * scale, 0.0F, std::max(0.0F, display.y - height))};
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const Color color = shulker_color(block_name);
    const bool light = 299 * color.r + 587 * color.g + 114 * color.b > 150000;
    const ImU32 text_color = light ? IM_COL32(20, 20, 20, 255) : IM_COL32_WHITE;
    draw->AddRectFilled(start, {start.x + width, start.y + height}, IM_COL32(color.r, color.g, color.b, 255), 3.0F * scale);
    draw->AddRect(start, {start.x + width, start.y + height}, IM_COL32(0, 0, 0, 150), 3.0F * scale);
    canvas::text(draw, canvas::Font::regular, 0.7F, {start.x + 4.0F * scale, start.y + 2.0F * scale}, text_color, "Shulker Box");
    for (int i = 0; i < 27; ++i) {
        const float x = start.x + 4.0F * scale + static_cast<float>(i % 9) * cell;
        const float y = start.y + 14.0F * scale + static_cast<float>(i / 9) * cell;
        draw->AddRectFilled({x, y}, {x + cell - scale, y + cell - scale}, IM_COL32(0, 0, 0, 90));
        const auto& item = entry.items[static_cast<std::size_t>(i)];
        if (item.count <= 0) continue;
        const std::string icon = item.icon_key.empty() ? icons::resolve_block(item.name, item.aux)
                                                        : icons::resolve(item.icon_atlas, item.icon_key, item.icon_frame);
        if (!icon.empty()) canvas::image(draw, icon, {x, y}, 16.0F, 16.0F, IM_COL32_WHITE);
        if (item.count > 1) {
            const std::string count = std::to_string(item.count);
            const ImVec2 count_pos{x + cell - canvas::text_width(canvas::Font::bold, 0.55F, count) - scale,
                                   y + cell - canvas::font_size(0.55F) - scale};
            canvas::text(draw, canvas::Font::bold, 0.55F, {count_pos.x + scale, count_pos.y + scale},
                         IM_COL32(0, 0, 0, 255), count);
            canvas::text(draw, canvas::Font::bold, 0.55F, count_pos, IM_COL32_WHITE, count);
        }
    }
}

const Registration<ShulkerPreview> registration;
}
