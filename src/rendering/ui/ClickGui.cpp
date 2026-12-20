#include "rendering/ui/ClickGui.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/replay/Editor.hpp"
#include "client/friends/Friends.hpp"
#include "client/macros/Macros.hpp"
#include "client/profiles/Profiles.hpp"
#include "modules/TargetFilter.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Text.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"
#include "modules/setting/Hotbar.hpp"
#include "platform/config/Profile.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/HotbarEditor.hpp"
#include "rendering/ui/hud/Frame.hpp"
#include "rendering/ui/Icons.hpp"
#include "rendering/ui/Language.hpp"
#include "rendering/ui/Notification.hpp"
#include "rendering/ui/Preferences.hpp"
#include "rendering/ui/Theme.hpp"
#include "rendering/ui/TouchButtons.hpp"
#include "rendering/ui/Widgets.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cstring>
#include <array>
#include <optional>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace bigtittes::rendering::ui {
namespace {

using namespace canvas;
using client::feature::Base;
using client::feature::Category;
using language::tr;

constexpr double kTooltipDelay = 0.25;
constexpr ImU32 kBlockColor = IM_COL32(250, 50, 56, 255);
constexpr ImU32 kListEntry = IM_COL32(37, 36, 37, 255);
constexpr ImU32 kListHover = IM_COL32(40, 39, 40, 255);
constexpr ImU32 kListBadge = IM_COL32(46, 45, 47, 255);
constexpr float kListEditorWidth = 110.0F;

client::feature::setting::List* list_editor = nullptr;
bool list_editor_sidecar = false;
ImVec2 list_editor_anchor{};
bool rendering_sidecar = false;
std::array<char, 160> list_input{};
client::feature::TargetFilter* filter_editor = nullptr;
ImVec2 filter_editor_anchor{};
bool rendering_filter_editor = false;

void toggle(client::feature::Base& feature) {
    feature.set_enabled(!feature.is_enabled());
    if (!preferences::get().toggle_alerts) {
        return;
    }
    notification::push(notification::Kind::toggle, std::string(tr("Module Toggled")),
                       std::string(feature.name()) + " " +
                           std::string(tr(feature.is_enabled() ? "has been enabled" : "has been disabled")));
}
namespace setting = client::feature::setting;

enum class Style {
    legit,
    blatant,
};

struct CategoryView {
    Category category;
    std::string_view icon;
    ImVec2 position{};
    bool visible = false;
    bool collapsed = false;
    float scroll = 0.0F;
    bool favorites = false;
    float scroll_hover = 0.0F;
    bool saved_visible = false;
};

struct FeatureView {
    bool expanded = false;
    float toggle_anim = 0.0F;
};

struct SettingView {
    float anim = 0.0F;
    widgets::ColorState color;
    ImU32 synced = 0;
    bool initialized = false;
    std::array<char, 160> text{};
};

std::array<CategoryView, client::feature::categories.size()> category_views{{
    {Category::combat, "combat"},
    {Category::visual, "render"},
    {Category::misc, "utility"},
    {Category::movement, "world"},
    {Category::player, "inventory"},
}};

CategoryView favorites_view{Category::combat, "newfavorites", {}, false, false, 0.0F, true};

struct OverlayFrame {
    ImVec2 position{};
    bool collapsed = false;
    bool loaded = false;
    float scroll = 0.0F;
    float scroll_hover = 0.0F;
    float height = 0.0F;
    int rendered_frame = -1;
};

constexpr float kFrameWidth = 110.0F;
constexpr float kFrameHeader = 18.0F;
constexpr float kFrameMaxHeight = 300.0F;

// a phone screen is shorter than a full frame once the touch scale kicks in, so frames also stop at the screen edge
float frame_max_height() {
    return std::max(kFrameHeader * 3.0F,
                    std::min(kFrameMaxHeight, ImGui::GetIO().DisplaySize.y / canvas::unit() - 16.0F));
}

std::vector<ImVec4> frame_bounds;
float main_frame_height = 0.0F;

bool overlays_open = false;
float overlays_anim = 0.0F;
std::unordered_map<const Base*, OverlayFrame> overlay_frames;

std::unordered_map<const Base*, FeatureView> feature_views;
std::unordered_map<const setting::Base*, SettingView> setting_views;

Style style = Style::blatant;
char search[64] = {};
char legit_search[64] = {};
char module_search[64] = {};
std::size_t module_search_length = 0;
float module_search_scroll = 0.0F;
float module_search_scroll_hover = 0.0F;
std::unordered_map<const Base*, float> nav_arrow_anim;
std::unordered_map<const Base*, float> card_shift;
std::array<float, 6> legit_row_hover{};
ImVec2 main_frame_position(32.0F, 32.0F);
bool main_settings_open = false;
bool main_collapsed = false;
bool friends_open = false;
bool friends_saved_open = false;
bool capturing_friend_bind = false;
// the module whose on-screen button is being set up (touch only)
const client::feature::Base* button_options = nullptr;
float button_options_anim = 0.0F;
struct FriendsView {
    ImVec2 position{};
    bool collapsed = false;
    float scroll = 0.0F;
    float scroll_hover = 0.0F;
    widgets::ColorState color;
    ImU32 synced = 0;
    bool initialized = false;
    std::array<float, 3> anim{};
    std::array<char, 64> input{};
};
FriendsView friends_view;
bool profiles_open = false;
bool profiles_saved_open = false;
enum class ProfilePopup { none, create, settings };
struct ProfilesView {
    ImVec2 position{};
    bool collapsed = false;
    float scroll = 0.0F;
    float scroll_hover = 0.0F;
    // edit hidden profiles: visibility boxes and reorder handles instead of binds
    bool editing = false;
    ProfilePopup popup = ProfilePopup::none;
    std::string popup_id;
    bool renaming = false;
    bool focus = false;
    std::array<char, 64> name{};
    // the profile waiting for its bind key
    std::string capturing;
    std::string status_id;
    std::string status;
    double status_until = 0.0;
    std::string dragging;
    std::array<float, 2> anim{};
};
ProfilesView profiles_view;
struct LegitProfilesView {
    // card whose details are open on the right, empty for the active profile
    std::string shown;
    bool settings = false;
    float scroll = 0.0F;
};
LegitProfilesView legit_profiles;
std::uint64_t profiles_generation = 0;
void render_profiles_frame();
bool macros_open = false;
bool macros_saved_open = false;
// typing a name, then waiting for its key, then the add editor
enum class MacroStage { typing, binding, adding };
struct MacrosView {
    ImVec2 position{};
    bool collapsed = false;
    float scroll = 0.0F;
    float scroll_hover = 0.0F;
    std::array<char, 96> input{};
    MacroStage stage = MacroStage::typing;
    client::macros::Macro draft;
    // row being edited (-1 none); draft holds its values until Update or the dots save them, Cancel drops them
    int editing = -1;
    float double_click_anim = 0.0F;
};
MacrosView macros_view;

int legit_selected = 1;
int legit_tab = 0;
Base* sidecar = nullptr;
Base* sidecar_shown = nullptr;
float sidecar_anim = 0.0F;
float sidecar_scroll = 0.0F;

bool capturing_bind = false;
Base* capturing_feature = nullptr;

widgets::ColorState accent_state;
widgets::ColorState gradient_state;

FeatureView& view_of(const Base& feature) {
    auto [entry, inserted] = feature_views.try_emplace(&feature);
    if (inserted) {
        entry->second.toggle_anim = feature.is_enabled() ? 1.0F : 0.0F;
    }
    return entry->second;
}

std::string_view category_label(Category category) {
    return tr(client::feature::category_name(category));
}

bool matches_search(std::string_view name) {
    if (search[0] == '\0') {
        return true;
    }
    const auto lower = [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    };
    std::string haystack(name);
    std::string needle(search);
    std::transform(haystack.begin(), haystack.end(), haystack.begin(), lower);
    std::transform(needle.begin(), needle.end(), needle.begin(), lower);
    return haystack.find(needle) != std::string::npos;
}

template <typename Visit>
void for_each_feature(Category category, Visit&& visit) {
    for (const auto& feature : client::feature::Manager::instance().features()) {
        if (feature->category() == category && feature->available() && !feature->broken() && matches_search(feature->name())) {
            visit(*feature);
        }
    }
}

template <typename Visit>
void for_each_feature(const CategoryView& view, Visit&& visit) {
    if (!view.favorites) {
        for_each_feature(view.category, visit);
        return;
    }
    for (const auto& feature : client::feature::Manager::instance().features()) {
        if (feature->is_favorite() && feature->available() && !feature->broken() && matches_search(feature->name())) {
            visit(*feature);
        }
    }
}

std::string_view key_name(int key) {
    return key == 0 ? std::string_view() : std::string_view(ImGui::GetKeyName(static_cast<ImGuiKey>(key)));
}

float list_row_height() {
    return rendering_sidecar ? 23.0F : 25.0F;
}

bool filter_row(const setting::Base& value) {
    return value.filter() != nullptr && !rendering_filter_editor;
}

float setting_height(const setting::Base& value) {
    if (filter_row(value)) {
        return value.filter()->kinds()[0] == &value ? list_row_height() : 0.0F;
    }
    switch (value.kind()) {
    case setting::Kind::boolean:
        return widgets::toggle_height;
    case setting::Kind::number:
        return widgets::slider_height;
    case setting::Kind::range:
        return widgets::slider_height;
    case setting::Kind::mode:
        return widgets::mode_height;
    case setting::Kind::text:
        return widgets::mode_height;
    case setting::Kind::list:
        return static_cast<const setting::List&>(value).compact() ? 0.0F : list_row_height();
    case setting::Kind::color: {
        const auto match = setting_views.find(&value);
        return widgets::color_height(match != setting_views.end() && match->second.color.expanded);
    }
    case setting::Kind::hotbar:
        return hotbar_editor::height(static_cast<const setting::Hotbar&>(value));
    }
    return widgets::toggle_height;
}

bool skips_row(const setting::Base& value) {
    if (filter_row(value)) {
        return value.filter()->kinds()[0] != &value;
    }
    return value.kind() == setting::Kind::list && static_cast<const setting::List&>(value).compact();
}

float settings_height(const Base& feature) {
    float total = 0.0F;
    for (const auto* value : feature.settings()) {
        if (!value->visible() || skips_row(*value)) {
            continue;
        }
        total += setting_height(*value);
    }
    return total;
}

ImU32 to_u32(const setting::Color::Value& value) {
    return ImGui::ColorConvertFloat4ToU32({value[0], value[1], value[2], value[3]});
}

void render_filter_row(ImDrawList* draw, client::feature::TargetFilter& filter, ImVec2 min, float width, int id) {
    ImGui::PushID(id);
    const float height = u(list_row_height());
    const bool clicked = button("filter", min, {width, height});
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    const bool open = filter_editor == &filter;
    const ImU32 primary = hovered || open ? theme::A : theme::Z;
    const std::string_view title = tr("Target Settings");
    std::string summary = filter.summary();
    while (summary.size() > 3 && text_width(Font::regular, 0.7F, summary) > width - u(30)) {
        summary.resize(summary.size() - 4);
        summary += "...";
    }
    if (rendering_sidecar) {
        const ImVec2 box(min.x + u(5), min.y + u(0.5F));
        const ImVec2 box_max(min.x + width - u(5), min.y + height - u(0.5F));
        draw->AddRectFilled(box, box_max, hovered ? kListHover : kListEntry, u(3));
        text(draw, Font::regular, 0.85F, {box.x + u(6), box.y + u(3)}, primary, title);
        text(draw, Font::regular, 0.7F, {box.x + u(6), box.y + u(12)}, theme::h, summary);
    } else {
        const ImVec2 box(min.x + u(5), min.y + u(2.5F));
        const ImVec2 box_max(min.x + width - u(5), min.y + height - u(2.5F));
        draw->AddRectFilled(box, box_max, open ? theme::accent().start : (hovered ? theme::W : theme::l));
        draw->AddRectFilled({box.x + u(0.5F), box.y + u(0.5F)}, {box_max.x - u(0.5F), box_max.y - u(0.5F)}, theme::i);
        const float title_y = min.y + height * 0.5F - u(3.5F);
        text_mid(draw, Font::regular, 0.9F, min.x + u(10), title_y, primary, title);
        text_mid(draw, Font::regular, 0.75F, min.x + u(10), title_y + u(7.5F), theme::h, summary);
    }
    if (clicked) {
        filter_editor = open ? nullptr : &filter;
        filter_editor_anchor = {min.x + width, min.y};
    }
}

std::unordered_map<const setting::Text*, std::string> text_buffers;

void render_setting(ImDrawList* draw, setting::Base& value, ImVec2 min, float width, ImU32 background, int id) {
    if (filter_row(value)) {
        render_filter_row(draw, *value.filter(), min, width, id);
        return;
    }
    auto& view = setting_views[&value];
    ImGui::PushID(id);
    switch (value.kind()) {
    case setting::Kind::boolean: {
        auto& boolean = static_cast<setting::Boolean&>(value);
        bool current = boolean.value();
        if (!view.initialized) {
            view.anim = current ? 1.0F : 0.0F;
            view.initialized = true;
        }
        const ImVec2 compact(min.x + width - u(29), min.y + u(3));
        const bool on_compact = boolean.compact_list() != nullptr &&
            ImGui::IsMouseHoveringRect(compact, {compact.x + u(10), compact.y + u(10)});
        if (widgets::toggle(draw, value.name(), current, view.anim, min, width, background) && !on_compact) {
            boolean.set_value(current);
        }
        if (setting::List* list = boolean.compact_list()) {
            const bool open = list_editor == list;
            draw->AddRectFilled(compact, {compact.x + u(10), compact.y + u(10)}, open ? theme::m : theme::i, u(1));
            draw->AddRect(compact, {compact.x + u(10), compact.y + u(10)}, open ? theme::y : theme::l, u(1), 0,
                          u(0.75F));
            const ImVec2 icon(compact.x + u(2.5F), compact.y + u(2.5F));
            image(draw, list->blocked() ? "newblockedlist" : "newallowedlist", icon, 5, 5,
                  on_compact || open ? theme::A : theme::Z);
            image(draw, list->blocked() ? "newblocked" : "newallowed", icon, 5, 5,
                  list->blocked() ? kBlockColor : theme::accent().start);
            if (on_compact) {
                tooltip(std::string(tr("Open")) + " " + std::string(list->name()));
            }
            if (on_compact && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                list_editor = open ? nullptr : list;
                list_editor_sidecar = rendering_sidecar;
                list_editor_anchor = {min.x + width, min.y};
                list_input[0] = '\0';
            }
        }
        break;
    }
    case setting::Kind::number: {
        auto& number = static_cast<setting::Number&>(value);
        double current = number.value();
        if (widgets::slider(draw, value.name(), current, number.minimum(), number.maximum(), number.step(),
                            number.suffix(), min, width, background)) {
            number.set_value(current);
        }
        break;
    }
    case setting::Kind::range: {
        auto& range = static_cast<setting::Range&>(value);
        double low = range.low();
        double high = range.high();
        if (widgets::range_slider(draw, value.name(), low, high, range.minimum(), range.maximum(), range.step(), min,
                                  width, background)) {
            range.set_values(low, high);
        }
        break;
    }
    case setting::Kind::mode: {
        auto& mode = static_cast<setting::Mode&>(value);
        int index = mode.index();
        if (widgets::mode(draw, value.name(), mode.options(), index, min, width, background)) {
            mode.set_index(index);
        }
        break;
    }
    case setting::Kind::color: {
        auto& color = static_cast<setting::Color&>(value);
        const ImU32 stored = to_u32(color.value());
        if (!view.initialized || stored != view.synced) {
            view.color.set(stored);
            view.synced = stored;
            view.initialized = true;
        }
        if (widgets::color(draw, value.name(), view.color, min, width, background)) {
            const ImVec4 next = ImGui::ColorConvertU32ToFloat4(view.color.rgb());
            color.set_value({next.x, next.y, next.z, next.w});
            view.synced = to_u32(color.value());
        }
        break;
    }
    case setting::Kind::text: {
        auto& text = static_cast<setting::Text&>(value);
        const float height = u(widgets::mode_height);
        text_mid(draw, Font::regular, 0.8F, min.x + u(5), min.y + height * 0.5F, theme::Z, tr(value.name()));
        const float label = text_width(Font::regular, 0.8F, tr(value.name())) + u(10);
        const ImVec2 field(min.x + label, min.y + u(2));
        const ImVec2 field_max(min.x + width - u(5), min.y + height - u(2));
        draw->AddRect(field, field_max, ImGui::IsMouseHoveringRect(field, field_max) ? theme::y : theme::l, u(4), 0,
                      u(0.75F));
        auto& buffer = text_buffers[&text];
        if (buffer.empty() || ImGui::GetActiveID() != ImGui::GetID("##text")) {
            buffer.assign(256, '\0');
            text.value().copy(buffer.data(), std::min<std::size_t>(text.value().size(), 255));
        }
        ImGui::PushFont(font(Font::regular), font_size(0.8F));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::Z);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {u(4), (field_max.y - field.y - font_size(0.8F)) * 0.5F});
        ImGui::SetCursorScreenPos(field);
        ImGui::SetNextItemWidth(field_max.x - field.x);
        if (ImGui::InputText("##text", buffer.data(), buffer.size())) {
            text.set_value(buffer.data());
        }
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
        ImGui::PopFont();
        break;
    }
    case setting::Kind::hotbar: {
        hotbar_editor::render_rows(draw, static_cast<setting::Hotbar&>(value), min, width);
        break;
    }
    case setting::Kind::list: {
        auto& list = static_cast<setting::List&>(value);
        if (list.compact()) {
            break;
        }
        const float height = u(setting_height(value));
        const bool clicked = button("list", min, {width, height});
        const bool hovered = ImGui::IsItemHovered();
        const bool open = list_editor == &list;
        const std::string title = list.display_title();
        std::string summary;
        for (const auto& entry : list.entries()) {
            if (!entry.enabled) {
                continue;
            }
            std::string next = summary.empty() ? entry.name : summary + ", " + entry.name;
            if (!summary.empty() && text_width(Font::regular, 0.7F, next) > width - u(40)) {
                summary += "...";
                break;
            }
            summary = std::move(next);
        }
        if (summary.empty()) {
            summary = "None";
        }
        const std::string count = std::to_string(list.entries().size());
        const ImU32 primary = hovered || open ? theme::A : theme::Z;
        const char* list_icon = list.blocked() ? "newblockedlist" : "newallowedlist";
        const char* mark_icon = list.blocked() ? "newblocked" : "newallowed";
        const ImU32 mark = list.blocked() ? kBlockColor : theme::accent().start;
        if (rendering_sidecar) {
            const ImVec2 box(min.x + u(5), min.y + u(0.5F));
            const ImVec2 box_max(min.x + width - u(5), min.y + height - u(0.5F));
            draw->AddRectFilled(box, box_max, hovered ? kListHover : kListEntry, u(3));
            const float badge_w = std::max(u(11), text_width(Font::regular, 0.68F, count) + u(6));
            const ImVec2 badge(box_max.x - u(4) - badge_w, box.y + u(3));
            draw->AddRectFilled(badge, {badge.x + badge_w, badge.y + u(10)}, hovered ? kListBadge : kListHover,
                                u(2.4F));
            text_mid(draw, Font::regular, 0.68F, badge.x + (badge_w - text_width(Font::regular, 0.68F, count)) * 0.5F,
                     badge.y + u(5), theme::A, count);
            text(draw, Font::regular, 0.85F, {box.x + u(17), box.y + u(3)}, hovered ? theme::A : theme::Z, title);
            text(draw, Font::regular, 0.7F, {box.x + u(17), box.y + u(12)}, theme::h, summary);
            const ImVec2 icon(box.x + u(6.5F), (box.y + box_max.y) * 0.5F - u(3));
            image(draw, list_icon, icon, 6, 6, primary);
            image(draw, mark_icon, icon, 6, 6, mark);
        } else {
            const ImVec2 box(min.x + u(5), min.y + u(2.5F));
            const ImVec2 box_max(min.x + width - u(5), min.y + height - u(2.5F));
            draw->AddRectFilled(box, box_max, open ? theme::accent().start : (hovered ? theme::W : theme::l));
            draw->AddRectFilled({box.x + u(0.5F), box.y + u(0.5F)}, {box_max.x - u(0.5F), box_max.y - u(0.5F)},
                                theme::i);
            const float title_y = min.y + height * 0.5F - u(3.5F);
            text_mid(draw, Font::regular, 0.9F, min.x + u(23), title_y, primary, title);
            text_mid(draw, Font::regular, 0.9F, min.x + width - u(10) - text_width(Font::regular, 0.9F, "10"), title_y,
                     primary, count);
            text_mid(draw, Font::regular, 0.75F, min.x + u(23), title_y + u(7.5F), theme::h, summary);
            const ImVec2 icon(min.x + u(10.5F), min.y + height * 0.5F - u(3));
            image(draw, list_icon, icon, 6, 6, primary);
            image(draw, mark_icon, icon, 6, 6, mark);
        }
        if (clicked) {
            list_editor = open ? nullptr : &list;
            list_editor_sidecar = rendering_sidecar;
            list_editor_anchor = {min.x + width, min.y};
            list_input[0] = '\0';
        }
        break;
    }
    }
    ImGui::PopID();
}

const void* described = nullptr;
double described_since = 0.0;
int described_frame = 0;

// a setting can be drawn twice in one frame (its category frame plus a search frame), so only a miss on
// two frames in a row clears it, otherwise the unhovered copy keeps restarting the delay
void describe_on_hover(const void* key, std::string_view description, ImVec2 min, ImVec2 max) {
    const int frame = ImGui::GetFrameCount();
    if (description.empty() || !ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) ||
        !ImGui::IsMouseHoveringRect(min, max)) {
        if (described == key && described_frame < frame - 1) {
            described = nullptr;
        }
        return;
    }
    described_frame = frame;
    if (described != key) {
        described = key;
        described_since = ImGui::GetTime();
    }
    if (ImGui::GetTime() - described_since >= kTooltipDelay) {
        tooltip(tr(description));
    }
}

void describe_on_hover(const setting::Base& value, ImVec2 min, ImVec2 max) {
    describe_on_hover(&value, value.description(), min, max);
}

void describe_row(int key, std::string_view description, ImVec2 min, float width, float height) {
    static int keys[32]{};
    describe_on_hover(&keys[key], description, min, {min.x + width, min.y + u(height)});
}

float render_settings(ImDrawList* draw, const Base& feature, ImVec2 min, float width, ImU32 background, int first_id) {
    const auto settings = feature.settings();
    const ImU32 child_background = background == theme::r ? theme::i : theme::r;
    float y = min.y;
    int id = first_id;
    for (std::size_t index = 0; index < settings.size(); ++index) {
        auto* value = settings[index];
        ++id;
        if (!value->visible() || skips_row(*value)) {
            continue;
        }
        const ImU32 row_background = value->has_parent() ? child_background : background;
        render_setting(draw, *value, {min.x, y}, width, row_background, id);
        const float height = u(setting_height(*value));
        if (!filter_row(*value)) {
            describe_on_hover(*value, {min.x, y}, {min.x + width, y + height});
        }
        if (value->kind() == setting::Kind::boolean) {
            for (std::size_t next = index + 1; next < settings.size(); ++next) {
                if (settings[next]->visible() && settings[next]->has_parent() && !skips_row(*settings[next])) {
                    image(draw, "dropdownnotch", {min.x + width / 8.0F, y + height - u(2)}, 7, 3, child_background);
                    break;
                }
                if (settings[next]->visible() && !skips_row(*settings[next])) {
                    break;
                }
            }
        }
        y += height;
    }
    return y - min.y;
}

bool touch_input() {
    const bool touch = (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_IsTouchScreen) != 0;
    client::feature::setting::Base::touch_screen = touch;
    return touch;
}

float preferences_height() {
    return widgets::mode_height + widgets::color_height(accent_state.expanded) +
        widgets::color_height(gradient_state.expanded) + widgets::mode_height +
        (touch_input() ? 0.0F : widgets::toggle_height) + widgets::toggle_height * 3.0F +
        (preferences::get().notifications ? widgets::toggle_height : 0.0F);
}

void render_preferences(ImDrawList* draw, ImVec2 min, float width) {
    const auto& prefs = preferences::get();
    float y = min.y;

    ImGui::PushID("preferences");
    int accent_mode = prefs.gradient ? 1 : 0;
    ImGui::PushID(0);
    if (widgets::mode(draw, "Accent", preferences::accent_modes, accent_mode, {min.x, y}, width, theme::r)) {
        preferences::set_gradient(accent_mode == 1);
    }
    ImGui::PopID();
    describe_row(0, "Solid: one accent color\nGradient: blends the accent color into the gradient color", {min.x, y},
                 width, widgets::mode_height);
    y += u(widgets::mode_height);

    ImGui::PushID(1);
    if (widgets::color(draw, "Accent color", accent_state, {min.x, y}, width, theme::r)) {
        preferences::set_accent(accent_state.rgb());
    }
    ImGui::PopID();
    describe_row(1, "Main color of the GUI", {min.x, y}, width, widgets::color_height(false));
    y += u(widgets::color_height(accent_state.expanded));

    ImGui::PushID(2);
    if (widgets::color(draw, "Gradient color", gradient_state, {min.x, y}, width, theme::r)) {
        preferences::set_gradient_end(gradient_state.rgb());
    }
    ImGui::PopID();
    describe_row(2, "Second color of the gradient", {min.x, y}, width, widgets::color_height(false));
    y += u(widgets::color_height(gradient_state.expanded));

    int language_index = prefs.language;
    ImGui::PushID(3);
    if (widgets::mode(draw, "Language", preferences::language_names, language_index, {min.x, y}, width, theme::r)) {
        preferences::set_language(language_index);
    }
    ImGui::PopID();
    describe_row(3, "Language of the GUI", {min.x, y}, width, widgets::mode_height);
    y += u(widgets::mode_height);

    if (!touch_input()) {
        ImGui::PushID(4);
        if (widgets::bind(draw, "Rebind GUI", "Change the bind of the GUI", prefs.bind, capturing_bind, {min.x, y},
                          width, theme::r)) {
            capturing_bind = !capturing_bind;
        }
        ImGui::PopID();
        y += u(widgets::toggle_height);
    }

    static float notifications_anim = prefs.notifications ? 1.0F : 0.0F;
    bool notifications = prefs.notifications;
    ImGui::PushID(5);
    if (widgets::toggle(draw, "Notifications", notifications, notifications_anim, {min.x, y}, width, theme::r)) {
        preferences::set_notifications(notifications);
    }
    ImGui::PopID();
    describe_row(5, "Shows notifications", {min.x, y}, width, widgets::toggle_height);
    y += u(widgets::toggle_height);

    if (prefs.notifications) {
        static float toggle_alerts_anim = prefs.toggle_alerts ? 1.0F : 0.0F;
        bool toggle_alerts = prefs.toggle_alerts;
        ImGui::PushID(6);
        if (widgets::toggle(draw, "Toggle alert", toggle_alerts, toggle_alerts_anim, {min.x, y}, width, theme::r)) {
            preferences::set_toggle_alerts(toggle_alerts);
        }
        ImGui::PopID();
        describe_row(6, "Notifies you if a module is enabled/disabled.", {min.x, y}, width, widgets::toggle_height);
        y += u(widgets::toggle_height);
    }

    static float tooltips_anim = prefs.show_tooltips ? 1.0F : 0.0F;
    bool show_tooltips = prefs.show_tooltips;
    ImGui::PushID(7);
    if (widgets::toggle(draw, "Show tooltips", show_tooltips, tooltips_anim, {min.x, y}, width, theme::r)) {
        preferences::set_show_tooltips(show_tooltips);
    }
    ImGui::PopID();
    describe_row(
        7, touch_input() ? "Toggles visibility of these\nHold a row to see its tooltip" : "Toggles visibility of these",
        {min.x, y}, width, widgets::toggle_height);
    y += u(widgets::toggle_height);

    static float legit_mode_anim = prefs.show_legit_mode ? 1.0F : 0.0F;
    bool show_legit_mode = prefs.show_legit_mode;
    ImGui::PushID(8);
    if (widgets::toggle(draw, "Show legit mode", show_legit_mode, legit_mode_anim, {min.x, y}, width, theme::r)) {
        preferences::set_show_legit_mode(show_legit_mode);
    }
    ImGui::PopID();
    describe_row(8, "Shows the button to switch to the legit mod menu", {min.x, y}, width, widgets::toggle_height);
    ImGui::PopID();
}

void render_module_row(ImDrawList* draw, Base& feature, ImVec2 min, float width, bool favorites_mode) {
    auto& view = view_of(feature);
    const float height = u(20);
    const ImVec2 max(min.x + width, min.y + height);
    const bool searching = search[0] != '\0';
    if (searching) {
        view.expanded = false;
    }

    bool right_clicked = false;
    const bool clicked = button("module", min, {width, height}, &right_clicked);
    const bool pressed = ImGui::IsItemActive();
    const bool hovered = ImGui::IsItemHovered();
    describe_on_hover(&feature, feature.description(), min, max);

    const bool capturing = capturing_feature == &feature;
    // phones have no keyboard to bind with, so the chip pins the module as an on-screen button instead
    const bool touch = touch_input();
    const bool on_screen = touch && touch_buttons::is_shown(feature);
    const bool show_bind = !searching &&
        (touch ? on_screen || pressed || view.expanded : feature.bind() != 0 || pressed || capturing || view.expanded);
    const bool show_star = !searching && view.expanded && !favorites_mode;
    const std::string_view bound =
        touch ? std::string_view() : (capturing ? std::string_view("...") : key_name(feature.bind()));
    const float chip_w = bound.size() <= 1 ? u(10) : text_width(Font::regular, 0.8F, bound) + u(5);

    float right = max.x - u(10) - u(8);
    ImVec2 chip_min{};
    ImVec2 chip_max{};
    if (show_bind) {
        right -= chip_w;
        chip_min = {right, min.y + u(5)};
        chip_max = {right + chip_w, chip_min.y + u(10)};
        right -= u(2.5F);
    }
    const float star_w = u(7);
    const ImVec2 star_center(right - star_w * 0.5F, min.y + height * 0.5F);

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool configurable = !feature.settings().empty();
    const bool on_dots = configurable && mouse.x >= max.x - u(touch_input() ? 20 : 13);
    const bool on_chip = show_bind && mouse.x >= chip_min.x && mouse.x <= chip_max.x;
    const bool on_star = show_star && std::abs(mouse.x - star_center.x) <= u(5);
    if ((right_clicked && configurable) || (clicked && on_dots)) {
        view.expanded = !view.expanded;
    } else if (clicked && on_chip) {
        if (touch) {
            button_options = &feature;
            button_options_anim = touch_buttons::is_shown(feature) ? 1.0F : 0.0F;
        } else {
            capturing_feature = capturing ? nullptr : &feature;
        }
    } else if (clicked && on_star) {
        feature.set_favorite(!feature.is_favorite());
    } else if (clicked) {
        toggle(feature);
    }

    const bool enabled = feature.is_enabled();
    ImU32 background = theme::i;
    ImU32 label = theme::Z;
    if (enabled) {
        background = theme::accent().start;
        label = theme::accent().text;
    } else if (pressed || view.expanded) {
        background = theme::m;
        label = theme::A;
    }
    const int background_start = draw->VtxBuffer.Size;
    draw->AddRectFilled(min, max, background);
    if (enabled) {
        theme::shade_accent(draw, background_start, min.x, max.x);
    }
    const float mid = min.y + height * 0.5F;
    text_mid(draw, Font::regular, 0.9F, min.x + u(6), mid, label, feature.name());

    const ImU32 dots = enabled ? label : (hovered && on_dots ? theme::A : theme::W);
    if (configurable) {
        image_centered(draw, "settingdots", {max.x - u(6.5F), mid}, 1.6F, 8, dots);
    }

    if (show_bind) {
        const ImU32 ink = enabled ? label : theme::A;
        draw->AddRectFilled(chip_min, chip_max, theme::rgb(255, 255, 255, 17), u(1.5F));
        if (on_screen) {
            image_centered(draw, touch_buttons::icon_name(feature), {chip_min.x + chip_w * 0.5F, mid}, 7, 7, ink);
        } else if (bound.empty()) {
            image_centered(draw, "newbind", {chip_min.x + chip_w * 0.5F, mid}, 5, 5, ink);
        } else {
            text_mid(draw, Font::regular, 0.8F, chip_min.x + (chip_w - text_width(Font::regular, 0.8F, bound)) * 0.5F,
                     mid, capturing ? theme::accent().start : ink, bound);
        }
    }
    if (show_star) {
        image_centered(draw, "newstar", star_center, 7, 6.4F,
                       feature.is_favorite() ? theme::I : (enabled ? label : theme::W));
    }
    if (enabled) {
        draw->AddRectFilled({min.x, max.y - u(0.5F)}, max, theme::l);
    }
}

void clamp_frame(ImVec2& position) {
    const ImVec2 screen(ImGui::GetIO().DisplaySize.x / unit(), ImGui::GetIO().DisplaySize.y / unit());
    // a mouse can park a frame mostly off screen and grab it back by its header; a finger can't, so on touch they stay
    // whole
    if (touch_input()) {
        position.x = std::clamp(position.x, 0.0F, std::max(0.0F, screen.x - kFrameWidth));
        position.y = std::clamp(position.y, 0.0F, std::max(0.0F, screen.y - kFrameHeader));
        return;
    }
    position.x =
        std::clamp(position.x, -0.75F * kFrameWidth, std::max(-0.75F * kFrameWidth, screen.x - 0.25F * kFrameWidth));
    position.y =
        std::clamp(position.y, -0.75F * kFrameHeader, std::max(-0.75F * kFrameHeader, screen.y - 0.5F * kFrameHeader));
}

ImVec2 free_frame_position() {
    const float screen_width = ImGui::GetIO().DisplaySize.x / unit();
    const float screen_height = ImGui::GetIO().DisplaySize.y / unit();
    float x = 32.0F;
    float y = 32.0F;
    while (y < screen_height) {
        const bool taken = std::any_of(frame_bounds.begin(), frame_bounds.end(), [&](const ImVec4& rect) {
            return x >= rect.x - 2.0F && x <= rect.x + rect.z + 2.0F && y >= rect.y - 4.0F &&
                y <= rect.y + rect.w + 4.0F;
        });
        if (!taken) {
            return {x, y};
        }
        x += 2.0F;
        if (x + kFrameWidth > screen_width) {
            x = 32.0F;
            y += 2.0F;
        }
    }
    return {32.0F, 32.0F};
}

std::string frame_key(std::string_view id, std::string_view field) {
    std::string key("gui.frame.");
    key += id;
    key += '.';
    key += field;
    return key;
}

void load_frame(std::string_view id, ImVec2& position, bool& collapsed) {
    position.x = static_cast<float>(platform::config::get_number(frame_key(id, "x"), position.x));
    position.y = static_cast<float>(platform::config::get_number(frame_key(id, "y"), position.y));
    collapsed = platform::config::get_bool(frame_key(id, "collapsed"), collapsed);
}

void save_frame(std::string_view id, ImVec2 position, bool collapsed) {
    platform::config::set_number(frame_key(id, "x"), position.x);
    platform::config::set_number(frame_key(id, "y"), position.y);
    platform::config::set_bool(frame_key(id, "collapsed"), collapsed);
}

std::string_view category_id(const CategoryView& category) {
    return category.favorites ? std::string_view("favorites") : client::feature::category_name(category.category);
}

bool frame_header_input(ImVec2 min, float width, ImVec2& position, bool& collapsed, float reserved_right,
                        bool* changed = nullptr) {
    const bool clicked = button("header", min, {width - u(reserved_right), u(kFrameHeader)});
    const ImGuiID id = ImGui::GetItemID();
    ImGuiStorage* storage = ImGui::GetStateStorage();
    if (ImGui::IsItemActivated()) {
        storage->SetFloat(id, position.x);
        storage->SetFloat(id + 1, position.y);
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0F)) {
        const ImVec2 drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.0F);
        position.x = std::floor(storage->GetFloat(id, position.x) + drag.x / unit());
        position.y = std::floor(storage->GetFloat(id + 1, position.y) + drag.y / unit());
    }
    if (ImGui::IsItemDeactivated() && changed != nullptr) {
        *changed = true;
    }
    if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(min, {min.x + width, min.y + u(kFrameHeader)}) &&
        ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        collapsed = !collapsed;
        if (changed != nullptr) {
            *changed = true;
        }
    }
    clamp_frame(position);
    return clicked;
}

float frame_body_height(float content) {
    return std::min(content, u(frame_max_height() - kFrameHeader));
}

bool scroll_input(ImVec2 origin, float width, float height, float content, float& offset) {
    const float track = u(frame_max_height() - kFrameHeader);
    const float overflow = std::max(0.0F, content - track);
    const ImVec2 body_min(origin.x, origin.y + u(kFrameHeader));
    const ImVec2 body_max(origin.x + width, origin.y + height);
    bool dragging = false;
    if (overflow > 0.0F) {
        const float thumb_h = std::min(track, track / content * u(frame_max_height()));
        const float thumb_y = body_min.y + offset / content * track;
        const float x = origin.x + width - u(3);
        button("scroll_thumb", {x - u(1), thumb_y}, {u(4), thumb_h});
        dragging = ImGui::IsItemActive();
        if (dragging) {
            offset += ImGui::GetIO().MouseDelta.y * content / u(frame_max_height());
        }
        if (ImGui::IsMouseHoveringRect(body_min, body_max) && ImGui::GetIO().MouseWheel != 0.0F) {
            offset -= ImGui::GetIO().MouseWheel * u(8);
        }
        if (!dragging) {
            widgets::touch_scroll(body_min, body_max, offset);
        }
    }
    offset = std::clamp(offset, 0.0F, overflow);
    return dragging;
}

void scroll_draw(ImDrawList* draw, ImVec2 origin, float width, float height, float content, float offset, bool dragging,
                 float& hover) {
    const float track = u(frame_max_height() - kFrameHeader);
    const float overflow = std::max(0.0F, content - track);
    const ImVec2 frame_max(origin.x + width, origin.y + height);
    const bool active = ImGui::IsMouseHoveringRect(origin, frame_max) || dragging;
    hover = approach(hover, active ? 1.0F : 0.0F, 0.15F);
    if (overflow <= 0.0F) {
        return;
    }
    if (offset > 0.0F) {
        draw->AddRectFilled({origin.x, origin.y + u(kFrameHeader)}, {frame_max.x, origin.y + u(kFrameHeader) + u(0.5F)},
                            theme::l);
    }
    const float top = origin.y + u(kFrameHeader);
    const float thumb_y = top + offset / content * track;
    const float thumb_h = std::min(top + track - thumb_y, track / content * u(frame_max_height()));
    const float x = frame_max.x - u(3);
    draw->AddRectFilled({x, top}, {x + u(2), top + track}, theme::rgb(31, 30, 31, static_cast<int>(255.0F * hover)),
                        u(1));
    draw->AddRectFilled({x, thumb_y}, {x + u(2), thumb_y + thumb_h},
                        theme::rgb(54, 53, 54, static_cast<int>(30.0F + 225.0F * hover)), u(1));
    if (offset < overflow) {
        draw->AddRectFilled({origin.x, frame_max.y - u(0.5F)}, frame_max, theme::s);
    }
}

void begin_frame_window(const char* id, ImVec2 position, ImVec2 size) {
    ImGui::SetNextWindowPos({u(position.x) - u(10), u(position.y) - u(10)});
    ImGui::SetNextWindowSize({size.x + u(20), size.y + u(20)});
    ImGui::Begin(id, nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings);
}

void render_category_frame(CategoryView& category) {
    const float width = u(kFrameWidth);
    const float header = u(kFrameHeader);

    float content = 0.0F;
    for_each_feature(category, [&](Base& feature) {
        content += u(20);
        if (view_of(feature).expanded) {
            content += u(settings_height(feature));
        }
    });
    const float body = category.collapsed ? 0.0F : frame_body_height(content);
    const float height = header + body + u(2);

    ImGui::PushID(category.favorites ? 1000 : static_cast<int>(category.category));
    std::string window_id("##frame_");
    window_id += category_id(category);
    begin_frame_window(window_id.c_str(), category.position, {width, height});
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin(u(category.position.x), u(category.position.y));
    frame_body(draw, origin, {origin.x + width, origin.y + height}, theme::i, 1.5F);

    const ImVec2 icon = scaled_size(category.icon, 3.5F);
    image_scaled(draw, category.icon, {origin.x + u(6), origin.y + header * 0.5F - icon.y * 0.5F + u(1)}, 3.5F,
                 theme::A);
    text_mid(draw, Font::regular, 0.9F, origin.x + u(6) + icon.x + u(4), origin.y + header * 0.5F + u(1), theme::A,
             category.favorites ? tr("Favorites") : category_label(category.category));

    bool changed = false;
    frame_header_input(origin, width, category.position, category.collapsed, 15.5F, &changed);
    const ImVec2 arrow_min(origin.x + width - u(15.5F), origin.y);
    if (button("collapse", arrow_min, {u(13), header})) {
        category.collapsed = !category.collapsed;
        changed = true;
    }
    image_centered(draw, category.collapsed ? "downexpand" : "upcollapse",
                   {arrow_min.x + u(6.5F), origin.y + header * 0.5F + u(0.5F)}, 4.8F, 2.4F,
                   ImGui::IsItemHovered() ? theme::A : theme::W);
    if (changed) {
        save_frame(category_id(category), category.position, category.collapsed);
    }

    if (!category.collapsed) {
        const ImVec2 body_min(origin.x, origin.y + header);
        const ImVec2 body_max(origin.x + width, body_min.y + body);
        const bool dragging = scroll_input(origin, width, height, content, category.scroll);

        draw->PushClipRect(body_min, body_max, true);
        float y = body_min.y - category.scroll;
        for_each_feature(category, [&](Base& feature) {
            ImGui::PushID(&feature);
            render_module_row(draw, feature, {origin.x, y}, width, category.favorites);
            y += u(20);
            if (view_of(feature).expanded) {
                int id = 0;
                y += render_settings(draw, feature, {origin.x, y}, width, theme::r, id);
            }
            ImGui::PopID();
        });
        draw->PopClipRect();
        scroll_draw(draw, origin, width, height, content, category.scroll, dragging, category.scroll_hover);
    }
    ImGui::End();
    ImGui::PopID();
    frame_bounds.push_back({category.position.x, category.position.y, kFrameWidth, height / unit()});
}

ImU32 brighten(ImU32 color, int amount) {
    const auto channel = [&](int shift) {
        return std::clamp(static_cast<int>((color >> shift) & 0xFF) + amount, 0, 255);
    };
    return theme::rgb(channel(IM_COL32_R_SHIFT), channel(IM_COL32_G_SHIFT), channel(IM_COL32_B_SHIFT),
                      static_cast<int>((color >> IM_COL32_A_SHIFT) & 0xFF));
}

void render_nav_button(ImDrawList* draw, ImVec2 min, float width, std::string_view icon, std::string_view label,
                       bool& linked, int id) {
    ImGui::PushID(id);
    const bool clicked = button("nav", min, {width, u(20)});
    const bool pressed = ImGui::IsItemActive();
    ImGui::PopID();
    if (clicked) {
        linked = !linked;
    }

    static std::unordered_map<int, float> arrows;
    float& arrow = arrows[id];
    arrow = approach(arrow, linked ? 1.0F : 0.0F, 0.15F);

    const ImU32 background = pressed || linked ? theme::m : theme::i;
    ImU32 tint = linked ? theme::accent().start : (pressed ? theme::A : theme::Z);
    if (linked && pressed) {
        tint = brighten(tint, 30);
    }
    draw->AddRectFilled(min, {min.x + width, min.y + u(20)}, background);
    const float mid = min.y + u(10);
    const ImVec2 size = scaled_size(icon, 3.1F);
    const float offset = icon == "inventory" ? u(1) : 0.0F;
    const int start = draw->VtxBuffer.Size;
    image_scaled(draw, icon, {min.x + u(8), mid - size.y * 0.5F - offset}, 3.1F, tint);
    text_mid(draw, Font::regular, 0.9F, min.x + u(19.72F), mid, tint, label);
    if (linked && !pressed) {
        theme::shade_accent(draw, start, min.x + u(5), min.x + u(19.72F) + text_width(Font::regular, 0.9F, label));
    }
    image(draw, "expandarrow", {min.x + width - u(10) + u(3.0F * arrow), mid - u(2)}, 4, 4, theme::W);
}

template <typename Visit>
void for_each_overlay(Visit&& visit) {
    for (const auto& feature : client::feature::Manager::instance().features()) {
        if (feature->category() == Category::overlay) {
            visit(*feature);
        }
    }
}

void render_overlay_row(ImDrawList* draw, Base& feature, ImVec2 min, float width) {
    auto& view = view_of(feature);
    const float height = u(20);
    const ImVec2 max(min.x + width, min.y + height);
    const float mid = min.y + height * 0.5F;

    if (button("overlay", min, {width, height})) {
        toggle(feature);
    }
    const bool hovered = ImGui::IsItemHovered();
    const ImU32 label = hovered ? theme::A : theme::Z;
    if (feature.id() == "overlay.inventory") {
        image_centered(draw, "inventory", {min.x + u(9), mid}, 7.0F, 7.0F, label);
    } else {
        image_centered(draw, "newtextgui", {min.x + u(9), mid}, 7.0F * 24 / 18, 7.0F, label);
    }
    text_mid(draw, Font::regular, 0.9F, min.x + u(17), mid, label, tr(feature.name()));
    view.toggle_anim = approach(view.toggle_anim, feature.is_enabled() ? 1.0F : 0.0F, 0.15F);
    widgets::render_switch(draw, {max.x - u(22), mid - u(3.5F)}, view.toggle_anim, hovered, theme::i);
}

void render_overlays_dim(ImDrawList* draw, ImVec2 origin, float width, float height) {
    overlays_anim = approach(overlays_anim, overlays_open ? 1.0F : 0.0F, 0.15F);
    if (overlays_anim <= 0.0F) {
        return;
    }
    draw->AddRectFilled({origin.x, origin.y + u(18)}, {origin.x + width, origin.y + height},
                        theme::rgb(0, 0, 0, static_cast<int>(120.0F * overlays_anim)), u(1.5F),
                        ImDrawFlags_RoundCornersBottom);
}

void render_overlays_panel(ImVec2 origin, float width, float height) {
    if (overlays_anim <= 0.0F) {
        return;
    }
    const ImVec2 mouse = ImGui::GetIO().MousePos;

    const float header = u(18);
    const float body_bottom = origin.y + height;
    float rows = 0.0F;
    for_each_overlay([&](Base&) {
        rows += 1.0F;
    });
    const float panel = header + u(0.5F) + u(20) * rows;
    const float eased = 1.0F - (1.0F - overlays_anim) * (1.0F - overlays_anim);
    const ImVec2 min(origin.x, std::max(origin.y + header, body_bottom - u(2) - panel * eased));

    if (overlays_open && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && mouse.x >= origin.x &&
        mouse.x <= origin.x + width && mouse.y >= origin.y && mouse.y < min.y) {
        overlays_open = false;
    }
    ImGui::SetNextWindowPos(min);
    ImGui::SetNextWindowSize({width, std::max(1.0F, body_bottom - min.y)});
    ImGui::Begin("##overlays_panel", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollWithMouse |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, {min.x + width, body_bottom}, theme::i, u(1.5F));

    const float mid = min.y + header * 0.5F;
    image_centered(draw, "newoverlays", {min.x + u(9), mid}, 7.0F * 22 / 18, 7.0F, theme::A);
    text_mid(draw, Font::regular, 0.9F, min.x + u(17), mid, theme::A, tr("Overlays"));
    const ImVec2 close_min(min.x + width - u(14), mid - u(5));
    if (button("overlays_close", close_min, {u(10), u(10)})) {
        overlays_open = false;
    }
    image_centered(draw, "newclose", {close_min.x + u(5), mid}, 7, 7, ImGui::IsItemHovered() ? theme::A : theme::h);
    draw->AddRectFilled({min.x, min.y + header}, {min.x + width, min.y + header + u(0.5F)}, theme::l);

    float y = min.y + header + u(0.5F);
    int id = 0;
    for_each_overlay([&](Base& feature) {
        ImGui::PushID(id++);
        render_overlay_row(draw, feature, {min.x, y}, width);
        ImGui::PopID();
        y += u(20);
    });
    ImGui::End();
}

std::string overlay_frame_id(const Base& feature) {
    std::string id("overlay.");
    id += feature.id();
    return id;
}

OverlayFrame& overlay_frame(const Base& feature) {
    auto& frame = overlay_frames[&feature];
    if (!frame.loaded) {
        frame.loaded = true;
        const std::string id = overlay_frame_id(feature);
        load_frame(id, frame.position, frame.collapsed);
    }
    return frame;
}

void save_overlay_frame(const Base& feature, const OverlayFrame& frame) {
    const std::string id = overlay_frame_id(feature);
    save_frame(id, frame.position, frame.collapsed);
}

void render_overlay_settings_frame(Base& feature, OverlayFrame& frame) {
    if (frame.position.x == 0.0F && frame.position.y == 0.0F) {
        if (feature.id() == "visual.arraylist") {
            constexpr float margin = 4.0F;
            const float screen_width = ImGui::GetIO().DisplaySize.x / unit();
            frame.position = {std::max(0.0F, screen_width - kFrameWidth - margin), margin};
        } else {
            frame.position = free_frame_position();
        }
        save_overlay_frame(feature, frame);
    }

    const float width = u(kFrameWidth);
    const float header = u(kFrameHeader);
    const float content = u(settings_height(feature));
    const float body = frame.collapsed ? 0.0F : frame_body_height(content);
    const float height = header + body + u(2);

    ImGui::PushID(&feature);
    std::string window_id("##frame_overlay_");
    window_id += feature.id();
    begin_frame_window(window_id.c_str(), frame.position, {width, height});
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin(u(frame.position.x), u(frame.position.y));
    frame_body(draw, origin, {origin.x + width, origin.y + height}, theme::i, 1.5F);
    const float mid = origin.y + header * 0.5F;
    const ImVec2 icon = image_size("newtextgui", 7.0F * 24 / 18, 7.0F);
    image(draw, "newtextgui", {origin.x + u(6), mid - icon.y * 0.5F}, 7.0F * 24 / 18, 7.0F, theme::A);
    text_mid(draw, Font::regular, 0.9F, origin.x + u(6) + icon.x + u(4), mid, theme::A, tr(feature.name()));

    bool changed = false;
    frame_header_input(origin, width, frame.position, frame.collapsed, 14.0F, &changed);
    const ImVec2 dots_min(origin.x + width - u(12), origin.y);
    if (button("dots", dots_min, {u(12), header})) {
        frame.collapsed = !frame.collapsed;
        changed = true;
    }
    image_centered(draw, "settingdots", {dots_min.x + u(5.5F), mid}, 1.6F, 8.0F, frame.collapsed ? theme::W : theme::f);
    if (changed) {
        save_overlay_frame(feature, frame);
    }

    if (!frame.collapsed) {
        const ImVec2 body_min(origin.x, origin.y + header);
        const ImVec2 body_max(origin.x + width, body_min.y + body);
        const bool dragging = scroll_input(origin, width, height, content, frame.scroll);
        draw->PushClipRect(body_min, body_max, true);
        int id = 0;
        render_settings(draw, feature, {origin.x, body_min.y - frame.scroll}, width, theme::r, id);
        draw->PopClipRect();
        scroll_draw(draw, origin, width, height, content, frame.scroll, dragging, frame.scroll_hover);
    }
    ImGui::End();
    ImGui::PopID();
    frame_bounds.push_back({frame.position.x, frame.position.y, kFrameWidth, height / unit()});
    frame.height = height / unit();
    frame.rendered_frame = ImGui::GetFrameCount();
}

void render_overlay_settings_frames() {
    for_each_overlay([&](Base& feature) {
        if (!feature.is_enabled()) {
            return;
        }
        auto& frame = overlay_frame(feature);
        render_overlay_settings_frame(feature, frame);
    });
}

void render_main_frame() {
    const float width = u(110);
    const float header = u(18);
    const float navigation = static_cast<float>(category_views.size());

    const float body = main_settings_open
        ? u(preferences_height())
        : u(0.5F) + u(20) * navigation + u(2) + font_size(0.625F) + u(2) + u(0.5F) + u(20) * 3 + u(0.5F) + u(18);
    const float height = header + (main_collapsed ? 0.0F : body);

    main_frame_height = height / unit();
    begin_frame_window("##frame_main", main_frame_position, {width, height});
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin(u(main_frame_position.x), u(main_frame_position.y));
    frame_body(draw, origin, {origin.x + width, origin.y + height}, theme::r, 1.5F);
    draw->AddRectFilled(origin, {origin.x + width, origin.y + header}, theme::i, u(1.5F), ImDrawFlags_RoundCornersTop);

    logo(draw, at(origin, 6, 5.0F), 7.0F);

    bool main_changed = false;
    if (frame_header_input(origin, width, main_frame_position, main_collapsed, 15.5F, &main_changed) &&
        ImGui::GetIO().KeyShift) {
        capturing_bind = true;
    }
    if (main_changed) {
        save_frame("main", main_frame_position, main_collapsed);
    }
    if (ImGui::IsItemHovered()) {
        tooltip(tr(touch_input() ? "Tap the BigTittes button to open the menu"
                                 : "Shift click any module button to bind it to a key. (You can shift click this to "
                                   "bind the GUI) Hold TAB to view modules binds."));
    }
    const ImVec2 settings_min(origin.x + width - u(15.5F), origin.y + u(2.5F));
    if (button("settings", settings_min, {u(13), u(13)})) {
        main_settings_open = !main_settings_open;
    }
    const bool hovered = ImGui::IsItemHovered();
    image_centered(draw, "newsettings", {settings_min.x + u(6.5F), settings_min.y + u(6.5F)}, 7.2F, 7.2F,
                   main_settings_open || hovered ? theme::A : theme::W);

    ImGui::BeginDisabled(overlays_anim > 0.0F);
    if (!main_collapsed) {
        float y = origin.y + header;
        if (main_settings_open) {
            render_preferences(draw, {origin.x, y}, width);
        } else {
            draw->AddRectFilled({origin.x, y}, {origin.x + width, y + u(0.5F)}, theme::m);
            y += u(0.5F);
            int id = 0;
            for (auto& category : category_views) {
                render_nav_button(draw, {origin.x, y}, width, category.icon, category_label(category.category),
                                  category.visible, id++);
                y += u(20);
            }
            y += u(2);
            std::string misc("  ");
            misc += tr("MISC");
            text(draw, Font::bold, 0.625F, {origin.x + u(4), y}, theme::h, misc);
            y += font_size(0.625F) + u(2);
            draw->AddRectFilled({origin.x, y}, {origin.x + width, y + u(0.5F)}, theme::m);
            y += u(0.5F);
            render_nav_button(draw, {origin.x, y}, width, "newfriends", tr("Friends"), friends_open, id++);
            y += u(20);
            render_nav_button(draw, {origin.x, y}, width, "newprofiles", tr("Profiles"), profiles_open, id++);
            y += u(20);
            render_nav_button(draw, {origin.x, y}, width, "newmacros", tr("Macros"), macros_open, id++);
            y += u(20);
            draw->AddRectFilled({origin.x, y}, {origin.x + width, y + u(0.5F)}, theme::m);
            y += u(0.5F);

            const ImVec2 bar(origin.x, y);
            draw->AddRectFilled(bar, {bar.x + width, bar.y + u(18)}, theme::i);
            const float bar_mid = bar.y + u(9);
            const auto hover_circle = [&](float center_x) {
                draw->AddCircleFilled({center_x, bar_mid}, u(5.5F), theme::rgb(255, 255, 255, 15), 24);
            };

            if (preferences::get().show_legit_mode) {
                if (button("legit", {bar.x + u(4), bar.y}, {u(11), u(18)})) {
                    style = Style::legit;
                }
                const bool legit_hovered = ImGui::IsItemHovered();
                if (legit_hovered) {
                    hover_circle(bar.x + u(9.5F));
                    tooltip(tr("Legit menu"));
                }
                image_centered(draw, "bigtittes_online", {bar.x + u(9.5F), bar_mid}, 6, 6,
                               legit_hovered ? theme::f : theme::W);
            }

            bool any_overlay = false;
            std::vector<const Base*> shown_overlays;
            for_each_overlay([&](Base& feature) {
                if (feature.is_enabled()) {
                    any_overlay = true;
                    shown_overlays.push_back(&feature);
                }
            });

            if (button("overlays", {bar.x + width - u(17), bar.y}, {u(11), u(18)})) {
                overlays_open = !overlays_open;
            }
            const bool overlays_hovered = ImGui::IsItemHovered();
            if (overlays_hovered) {
                hover_circle(bar.x + width - u(11.5F));
                tooltip(tr("Open overlays menu"));
            }
            ImU32 overlays_tint = overlays_hovered ? theme::f : theme::W;
            if (any_overlay) {
                overlays_tint = overlays_hovered ? brighten(theme::accent().start, 10) : theme::accent().start;
            }
            image_centered(draw, "newoverlays", {bar.x + width - u(11.5F), bar_mid}, 4.8F * 22 / 18, 4.8F,
                           overlays_tint);

            float indicator_x = bar.x + width - u(25.5F);
            for (std::size_t index = 0; index < shown_overlays.size(); ++index) {
                image_centered(draw, "newtextgui", {indicator_x, bar_mid}, 5.0F * 24 / 18, 5.0F, theme::W);
                indicator_x -= u(5 + 5);
            }

            const float favorites_x = indicator_x;
            if (button("favorites", {favorites_x - u(5.5F), bar.y}, {u(11), u(18)})) {
                favorites_view.visible = !favorites_view.visible;
            }
            const bool favorites_hovered = ImGui::IsItemHovered();
            if (favorites_hovered) {
                tooltip(tr("Favorites"));
            }
            const ImU32 favorites_tint = favorites_view.visible
                ? (favorites_hovered ? theme::rgb(255, 160, 84) : theme::I)
                : (favorites_hovered ? theme::f : theme::W);
            image_centered(draw, "newfavorites", {favorites_x, bar_mid}, 6.4F, 6.4F, favorites_tint);
        }
    }
    ImGui::EndDisabled();
    if (!main_collapsed) {
        render_overlays_dim(draw, origin, width, height);
    }
    ImGui::End();
    if (!main_collapsed) {
        render_overlays_panel(origin, width, height);
    }
}

void render_binds() {
    const ImGuiIO& io = ImGui::GetIO();
    if (!ImGui::IsKeyDown(ImGuiKey_Tab) || io.WantTextInput) {
        return;
    }

    std::vector<std::pair<std::string_view, std::string_view>> rows;
    rows.emplace_back(tr("GUI"),
                      capturing_bind ? std::string_view("...")
                                     : std::string_view(ImGui::GetKeyName(preferences::get().bind)));
    for (const auto& feature : client::feature::Manager::instance().features()) {
        if (feature->bind() != 0) {
            rows.emplace_back(feature->name(), key_name(feature->bind()));
        }
    }

    const float width = u(110);
    const float row_height = u(15);
    const float height = u(18) + row_height * static_cast<float>(rows.size());
    ImGui::SetNextWindowPos({io.DisplaySize.x * 0.5F - width * 0.5F - u(10), io.DisplaySize.y - height - u(40)});
    ImGui::SetNextWindowSize({width + u(20), height + u(20)});
    ImGui::Begin("##binds", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin(ImGui::GetWindowPos().x + u(10), ImGui::GetWindowPos().y + u(10));
    frame_body(draw, origin, {origin.x + width, origin.y + height}, theme::r, 1.5F);
    draw->AddRectFilled(origin, {origin.x + width, origin.y + u(18)}, theme::i, u(1.5F), ImDrawFlags_RoundCornersTop);
    image_centered(draw, "newbind", {origin.x + u(10), origin.y + u(9)}, 6, 6, theme::A);
    text_mid(draw, Font::regular, 0.9F, origin.x + u(18), origin.y + u(9), theme::A, tr("Binds"));

    float mid = origin.y + u(18) + row_height * 0.5F;
    for (const auto& [label, key] : rows) {
        text_mid(draw, Font::regular, 0.85F, origin.x + u(6), mid, theme::Z, label);
        const float key_w = text_width(Font::regular, 0.75F, key);
        const ImVec2 chip_max(origin.x + width - u(5), mid + u(5));
        const ImVec2 chip_min(chip_max.x - key_w - u(6), mid - u(5));
        draw->AddRectFilled(chip_min, chip_max, theme::chip, u(1.5F));
        text_mid(draw, Font::regular, 0.75F, chip_min.x + u(3), mid, theme::A, key);
        mid += row_height;
    }
    ImGui::End();
}

std::array<CategoryView*, category_views.size() + 1> all_category_frames() {
    std::array<CategoryView*, category_views.size() + 1> frames{};
    for (std::size_t index = 0; index < category_views.size(); ++index) {
        frames[index] = &category_views[index];
    }
    frames.back() = &favorites_view;
    return frames;
}

bool module_search_matches(std::string_view name) {
    const auto lower = [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    };
    std::string haystack(name);
    std::string needle(module_search);
    std::transform(haystack.begin(), haystack.end(), haystack.begin(), lower);
    std::transform(needle.begin(), needle.end(), needle.begin(), lower);
    return haystack.find(needle) != std::string::npos;
}

void render_search_frame() {
    const float width = u(kFrameWidth);
    const float header = u(16);
    const std::size_t length = std::strlen(module_search);
    if (length != module_search_length) {
        module_search_length = length;
        module_search_scroll = 0.0F;
        for (const auto& feature : client::feature::Manager::instance().features()) {
            view_of(*feature).expanded = false;
        }
    }
    std::vector<Base*> listed;
    if (length > 0) {
        for (const auto& feature : client::feature::Manager::instance().features()) {
            if (feature->category() != Category::overlay && !client::feature::is_hud_module(feature->category()) &&
                (feature->available() && !feature->broken()) && module_search_matches(feature->name())) {
                listed.push_back(feature.get());
            }
        }
    }
    float content = 0.0F;
    for (Base* feature : listed) {
        content += u(20);
        if (view_of(*feature).expanded) {
            content += u(settings_height(*feature));
        }
    }
    const float body = listed.empty() ? 0.0F : frame_body_height(content);
    const float height = header + body + (listed.empty() ? 0.0F : u(2));
    const ImVec2 position(std::floor(ImGui::GetIO().DisplaySize.x / unit() * 0.5F - kFrameWidth * 0.5F), 7.0F);

    ImGui::PushID("module_search");
    begin_frame_window("##frame_search", position, {width, height});
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin(u(position.x), u(position.y));
    frame_body(draw, origin, {origin.x + width, origin.y + height}, theme::i, 1.5F);

    ImGui::PushFont(font(Font::regular), font_size(0.9F));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::A);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0F, (header - font_size(0.9F)) * 0.5F});
    const bool legit_switch = preferences::get().show_legit_mode;
    float input_x = origin.x + u(6);
    if (legit_switch) {
        const ImVec2 switch_min(origin.x + u(3), origin.y + u(1));
        if (button("legit_switch", switch_min, {u(18), header - u(2)})) {
            module_search[0] = '\0';
            style = Style::legit;
        }
        const ImU32 tint = ImGui::IsItemHovered() ? brighten(theme::accent().start, 30) : theme::accent().start;
        image_centered(draw, "legit_switch", {switch_min.x + u(9), origin.y + header * 0.5F}, 11, 6.1F, tint);
        draw->AddRectFilled({switch_min.x + u(19), origin.y + u(5)},
                            {switch_min.x + u(19.75F), origin.y + header - u(5)}, theme::rgb(100, 100, 100, 255));
        input_x = switch_min.x + u(22);
    }
    ImGui::SetCursorScreenPos({input_x, origin.y});
    ImGui::SetNextItemWidth(origin.x + width - u(16) - input_x);
    ImGui::InputTextWithHint("##module_search", std::string(tr("Search")).c_str(), module_search,
                             sizeof(module_search));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    ImGui::PopFont();

    const ImVec2 icon_min(origin.x + width - u(14), origin.y);
    if (length > 0) {
        if (button("clear", icon_min, {u(12), header})) {
            module_search[0] = '\0';
        }
        image_centered(draw, "newclose", {icon_min.x + u(6), origin.y + header * 0.5F}, 8, 8,
                       ImGui::IsItemHovered() ? theme::A : theme::W);
    } else {
        image_centered(draw, "newsearch", {icon_min.x + u(6), origin.y + header * 0.5F}, 6, 6, theme::W);
    }

    if (!listed.empty()) {
        const ImVec2 body_min(origin.x, origin.y + header);
        const ImVec2 body_max(origin.x + width, body_min.y + body);
        const bool dragging = scroll_input(origin, width, height, content, module_search_scroll);
        draw->PushClipRect(body_min, body_max, true);
        float y = body_min.y - module_search_scroll;
        for (Base* feature : listed) {
            ImGui::PushID(feature);
            render_module_row(draw, *feature, {origin.x, y}, width, false);
            y += u(20);
            if (view_of(*feature).expanded) {
                int id = 0;
                y += render_settings(draw, *feature, {origin.x, y}, width, theme::r, id);
            }
            ImGui::PopID();
        }
        draw->PopClipRect();
        scroll_draw(draw, origin, width, height, content, module_search_scroll, dragging, module_search_scroll_hover);
    }
    ImGui::End();
    ImGui::PopID();
    frame_bounds.push_back({position.x, position.y, kFrameWidth, height / unit()});
}

void render_friends_frame();
void render_macros_frame();
float render_friend_rows(ImDrawList* draw, ImVec2 min, float width);
float render_friend_settings(ImDrawList* draw, ImVec2 min, float width);

void render_blatant() {
    frame_bounds.clear();
    render_main_frame();
    clamp_frame(main_frame_position);
    frame_bounds.push_back({main_frame_position.x, main_frame_position.y, kFrameWidth, main_frame_height});

    for (auto* frame : all_category_frames()) {
        auto& category = *frame;
        if (category.visible != category.saved_visible) {
            category.saved_visible = category.visible;
            platform::config::set_bool(frame_key(category_id(category), "visible"), category.visible);
        }
        if (!category.visible) {
            continue;
        }
        if (category.position.x == 0.0F && category.position.y == 0.0F) {
            category.position = free_frame_position();
            save_frame(category_id(category), category.position, category.collapsed);
        }
        render_category_frame(category);
    }
    if (friends_open != friends_saved_open) {
        friends_saved_open = friends_open;
        platform::config::set_bool(frame_key("friends", "visible"), friends_open);
    }
    render_friends_frame();
    if (macros_open != macros_saved_open) {
        macros_saved_open = macros_open;
        platform::config::set_bool(frame_key("macros", "visible"), macros_open);
    }
    render_macros_frame();
    if (profiles_open != profiles_saved_open) {
        profiles_saved_open = profiles_open;
        platform::config::set_bool(frame_key("profiles", "visible"), profiles_open);
    }
    render_profiles_frame();
    render_search_frame();
    render_overlay_settings_frames();
}

float friends_settings_height(const client::friends::Settings& settings) {
    return widgets::toggle_height * 3.0F +
        (settings.recolor_visuals ? widgets::color_height(friends_view.color.expanded) : 0.0F) +
        (touch_input() ? 0.0F : widgets::toggle_height);
}

float render_friend_rows(ImDrawList* draw, ImVec2 min, float width) {
    float y = min.y;
    const float input_h = u(16);
    const ImVec2 field(min.x + u(5), y + u(2));
    const float field_w = width - u(10);
    draw->AddRect(field, {field.x + field_w, field.y + input_h},
                  ImGui::IsMouseHoveringRect(field, {field.x + field_w, field.y + input_h}) ? theme::y : theme::l, u(4),
                  0, u(0.75F));
    ImGui::PushFont(font(Font::regular), font_size(0.8F));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::Z);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, theme::h);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {u(4), (input_h - font_size(0.8F)) * 0.5F});
    ImGui::SetCursorScreenPos(field);
    ImGui::SetNextItemWidth(field_w - u(14));
    const bool submitted =
        ImGui::InputTextWithHint("##friend", std::string(tr("Minecraft username")).c_str(), friends_view.input.data(),
                                 friends_view.input.size(), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    ImGui::PopFont();
    const ImVec2 action(field.x + field_w - u(12), field.y + (input_h - u(10)) * 0.5F);
    const bool added = button("add_friend", action, {u(10), u(10)});
    const ImU32 accent = theme::accent().start;
    image_centered(draw, "newadd", {action.x + u(5), action.y + u(5)}, 6, 6,
                   ImGui::IsItemHovered() ? theme::lerp(accent, theme::white, 0.25F) : accent);
    if ((submitted || added) && friends_view.input[0] != '\0') {
        client::friends::add(friends_view.input.data());
        friends_view.input[0] = '\0';
    }
    y += u(20);

    const auto friends = client::friends::list();
    const float row_h = u(17.5F);
    const float inset = u(5);
    if (friends.empty()) {
        text_mid(draw, Font::regular, 0.8F, min.x + inset + u(3), y + row_h * 0.5F, theme::h, tr("No friends added"));
        return y + row_h - min.y;
    }
    for (std::size_t index = 0; index < friends.size(); ++index) {
        const auto& entry = friends[index];
        const ImVec2 row(min.x, y);
        ImGui::PushID(static_cast<int>(index));
        const ImVec2 remove_at(row.x + width - inset - u(13), row.y);
        const bool remove_hovered = ImGui::IsMouseHoveringRect(remove_at, {remove_at.x + u(8), remove_at.y + row_h});
        const bool removed = button("remove", remove_at, {u(8), row_h});
        const bool toggled =
            !remove_hovered && button("entry", {row.x + inset, row.y}, {width - inset * 2.0F - u(13), row_h});
        const bool hovered = ImGui::IsMouseHoveringRect({row.x + inset, row.y}, {row.x + width - inset, row.y + row_h});
        ImGui::PopID();
        draw->AddRectFilled({row.x + inset, row.y + u(1)}, {row.x + width - inset, row.y + row_h - u(1)}, theme::m);
        if (hovered) {
            draw->AddRectFilled({row.x + inset + u(0.5F), row.y + u(1.5F)},
                                {row.x + width - inset - u(0.5F), row.y + row_h - u(1.5F)}, theme::i);
            tooltip(tr(remove_hovered ? "Remove friend from list" : "Toggle friend between Active and Inactive"));
        }
        const float mid = row.y + row_h * 0.5F;
        const ImVec2 dot(row.x + inset + u(5), mid - u(2.5F));
        if (entry.targeted) {
            draw->AddRectFilled(dot, {dot.x + u(5), dot.y + u(5)}, accent, u(0.5F));
        } else {
            draw->AddRect(dot, {dot.x + u(5), dot.y + u(5)}, theme::W, u(0.5F), 0, u(1));
        }
        // hovering shows the real name behind an alias
        const std::string shown = hovered ? entry.name : client::friends::shown_name(entry);
        const ImU32 color = entry.targeted ? (hovered ? theme::A : theme::Z) : (hovered ? theme::Z : theme::h);
        draw->PushClipRect({row.x + inset + u(15), row.y}, {remove_at.x - u(2), row.y + row_h}, true);
        text_mid(draw, Font::regular, 0.9F, row.x + inset + u(15), mid, color, shown);
        draw->PopClipRect();
        image_centered(draw, "newclose", {remove_at.x + u(4), mid}, 10, 10, remove_hovered ? theme::A : theme::W);
        if (removed) {
            client::friends::remove(index);
            break;
        }
        if (toggled) {
            client::friends::toggle_targeted(index);
        }
        y += row_h;
    }
    return y - min.y;
}

float render_friend_settings(ImDrawList* draw, ImVec2 min, float width) {
    const auto settings = client::friends::settings();
    float y = min.y;
    ImGui::PushID("friend_settings");
    bool use_friends = settings.use_friends;
    if (widgets::toggle(draw, tr("Use friends"), use_friends, friends_view.anim[0], {min.x, y}, width, theme::r)) {
        client::friends::set_use_friends(use_friends);
    }
    describe_row(10,
                 "If enabled, any usernames inside your friends list will be excluded from certain modules\nFor "
                 "example they will not be targeted by Killaura",
                 {min.x, y}, width, widgets::toggle_height);
    y += u(widgets::toggle_height);
    bool use_alias = settings.use_alias;
    ImGui::PushID(1);
    if (widgets::toggle(draw, tr("Use alias"), use_alias, friends_view.anim[1], {min.x, y}, width, theme::r)) {
        client::friends::set_use_alias(use_alias);
    }
    ImGui::PopID();
    describe_row(11, "Shows a friend's alias instead of their name in the list", {min.x, y}, width,
                 widgets::toggle_height);
    y += u(widgets::toggle_height);
    bool recolor = settings.recolor_visuals;
    ImGui::PushID(2);
    if (widgets::toggle(draw, tr("Recolor visuals"), recolor, friends_view.anim[2], {min.x, y}, width, theme::r)) {
        client::friends::set_recolor_visuals(recolor);
    }
    ImGui::PopID();
    describe_row(12, "Re-colors certain render modules to use \"Friends Color\" on friends", {min.x, y}, width,
                 widgets::toggle_height);
    y += u(widgets::toggle_height);
    if (settings.recolor_visuals) {
        const ImU32 stored = ImGui::ColorConvertFloat4ToU32(
            {settings.color[0], settings.color[1], settings.color[2], settings.color[3]});
        if (!friends_view.initialized || stored != friends_view.synced) {
            friends_view.color.set(stored);
            friends_view.synced = stored;
            friends_view.initialized = true;
        }
        ImGui::PushID(3);
        if (widgets::color(draw, tr("Friends Color"), friends_view.color, {min.x, y}, width, theme::i)) {
            const ImVec4 next = ImGui::ColorConvertU32ToFloat4(friends_view.color.rgb());
            client::friends::set_color({next.x, next.y, next.z, next.w});
            friends_view.synced = friends_view.color.rgb();
        }
        ImGui::PopID();
        describe_row(13, "Color used for friends by render modules", {min.x, y}, width, widgets::color_height(false));
        y += u(widgets::color_height(friends_view.color.expanded));
    }
    if (!touch_input()) {
        ImGui::PushID(4);
        if (widgets::bind(draw, tr("Add friend bind"), tr("Adds or removes the player you are looking at"),
                          static_cast<ImGuiKey>(settings.bind), capturing_friend_bind, {min.x, y}, width, theme::r)) {
            capturing_friend_bind = !capturing_friend_bind;
        }
        ImGui::PopID();
        y += u(widgets::toggle_height);
    }
    ImGui::PopID();
    return y - min.y;
}

void render_friends_frame() {
    if (!friends_open) {
        return;
    }
    if (friends_view.position.x == 0.0F && friends_view.position.y == 0.0F) {
        friends_view.position = free_frame_position();
        save_frame("friends", friends_view.position, friends_view.collapsed);
    }
    const float width = u(kFrameWidth);
    const float header = u(kFrameHeader);
    const auto settings = client::friends::settings();
    const std::size_t count = std::max<std::size_t>(1, client::friends::list().size());
    const float content = u(20) + u(17.5F) * static_cast<float>(count) + u(4) + u(friends_settings_height(settings));
    const float body = friends_view.collapsed ? 0.0F : frame_body_height(content);
    const float height = header + body + u(2);

    ImGui::PushID("friends_frame");
    begin_frame_window("##frame_friends", friends_view.position, {width, height});
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin(u(friends_view.position.x), u(friends_view.position.y));
    frame_body(draw, origin, {origin.x + width, origin.y + height}, theme::i, 1.5F);
    const ImVec2 icon = scaled_size("newfriends", 3.5F);
    image_scaled(draw, "newfriends", {origin.x + u(6), origin.y + header * 0.5F - icon.y * 0.5F + u(1)}, 3.5F,
                 theme::A);
    text_mid(draw, Font::regular, 0.9F, origin.x + u(6) + icon.x + u(4), origin.y + header * 0.5F + u(1), theme::A,
             tr("Friends"));

    bool changed = false;
    frame_header_input(origin, width, friends_view.position, friends_view.collapsed, 15.5F, &changed);
    const ImVec2 arrow_min(origin.x + width - u(15.5F), origin.y);
    if (button("collapse", arrow_min, {u(13), header})) {
        friends_view.collapsed = !friends_view.collapsed;
        changed = true;
    }
    image_centered(draw, friends_view.collapsed ? "downexpand" : "upcollapse",
                   {arrow_min.x + u(6.5F), origin.y + header * 0.5F + u(0.5F)}, 4.8F, 2.4F,
                   ImGui::IsItemHovered() ? theme::A : theme::W);
    if (changed) {
        save_frame("friends", friends_view.position, friends_view.collapsed);
    }
    if (!friends_view.collapsed) {
        const ImVec2 body_min(origin.x, origin.y + header);
        const ImVec2 body_max(origin.x + width, body_min.y + body);
        const bool dragging = scroll_input(origin, width, height, content, friends_view.scroll);
        draw->PushClipRect(body_min, body_max, true);
        float y = body_min.y - friends_view.scroll;
        y += render_friend_rows(draw, {origin.x, y}, width);
        draw->AddRectFilled({origin.x, y + u(1.75F)}, {origin.x + width, y + u(2.25F)}, theme::m);
        y += u(4);
        render_friend_settings(draw, {origin.x, y}, width);
        draw->PopClipRect();
        scroll_draw(draw, origin, width, height, content, friends_view.scroll, dragging, friends_view.scroll_hover);
    }
    ImGui::End();
    ImGui::PopID();
    frame_bounds.push_back({friends_view.position.x, friends_view.position.y, kFrameWidth, height / unit()});
}

enum class MacroEdit { none, confirm, cancel, remove };

float macro_editor_height(const client::macros::Macro& macro) {
    return widgets::slider_height + widgets::toggle_height + (macro.double_click ? widgets::slider_height : 5.0F) +
        22.0F;
}

// delay, double click and its delay, then the button row; adding shows Cancel/Add, editing a trash can, Cancel and
// Update
MacroEdit render_macro_editor(ImDrawList* draw, ImVec2 min, float width, client::macros::Macro& macro, bool adding) {
    MacroEdit result = MacroEdit::none;
    float y = min.y;
    ImGui::PushID("macro_editor");
    if (widgets::range_slider(draw, tr("Delay"), macro.delay_low, macro.delay_high, 1.0, 1000.0, 1.0, {min.x, y}, width,
                              theme::i)) {
    }
    describe_row(16, "How long to wait after using the item before switching back to your old slot (ms)", {min.x, y},
                 width, widgets::slider_height);
    y += u(widgets::slider_height);
    ImGui::PushID(1);
    widgets::toggle(draw, tr("Double Click"), macro.double_click, macros_view.double_click_anim, {min.x, y}, width,
                    theme::i);
    ImGui::PopID();
    describe_row(17, "Uses the item a second time before switching back", {min.x, y}, width, widgets::toggle_height);
    y += u(widgets::toggle_height);
    if (macro.double_click) {
        ImGui::PushID(2);
        widgets::range_slider(draw, tr("Double Click Delay"), macro.double_click_low, macro.double_click_high, 1.0,
                              1000.0, 1.0, {min.x, y}, width, theme::i);
        ImGui::PopID();
        describe_row(18, "Time between the first and second use (ms)", {min.x, y}, width, widgets::slider_height);
        y += u(widgets::slider_height);
    } else {
        y += u(5);
    }
    const float unit_w = (width - u(25)) / 5.0F;
    float x = min.x + u(10);
    const float button_h = u(18);
    const auto text_button = [&](const char* id, ImVec2 at, float w, std::string_view label, ImU32 accent) {
        const bool pressed = button(id, at, {w, button_h});
        const bool hovered = ImGui::IsItemHovered();
        draw->AddRect(at, {at.x + w, at.y + button_h}, hovered ? accent : theme::l, u(3), 0, u(0.75F));
        const float label_w = text_width(Font::regular, 0.8F, label);
        text_mid(draw, Font::regular, 0.8F, at.x + (w - label_w) * 0.5F, at.y + button_h * 0.5F,
                 hovered ? accent : theme::Z, label);
        return pressed;
    };
    if (!adding) {
        const ImVec2 trash(x, y);
        if (button("trash", trash, {unit_w, button_h})) {
            result = MacroEdit::remove;
        }
        image_centered(draw, "newtrash", {trash.x + unit_w * 0.5F, trash.y + button_h * 0.5F}, 8, 8,
                       ImGui::IsItemHovered() ? theme::lerp(theme::W, IM_COL32(230, 70, 70, 255), 0.8F) : theme::W);
    }
    x += unit_w + u(2.5F);
    if (text_button("cancel", {x, y}, unit_w * 2.0F, tr("Cancel"), IM_COL32(230, 70, 70, 255))) {
        result = MacroEdit::cancel;
    }
    x += unit_w * 2.0F + u(2.5F);
    if (text_button("confirm", {x, y}, unit_w * 2.0F, tr(adding ? "Add" : "Update"), theme::accent().start)) {
        result = MacroEdit::confirm;
    }
    ImGui::PopID();
    return result;
}

float macros_content_height(const std::vector<client::macros::Macro>& list) {
    float content = macros_view.stage == MacroStage::adding ? u(20) + u(macro_editor_height(macros_view.draft)) : u(20);
    for (std::size_t index = 0; index < list.size(); ++index) {
        content +=
            static_cast<int>(index) == macros_view.editing ? u(20) + u(macro_editor_height(macros_view.draft)) : u(18);
    }
    return content + u(2);
}

float render_macro_input(ImDrawList* draw, ImVec2 min, float width) {
    if (macros_view.stage == MacroStage::adding) {
        const float name_w = text_width(Font::regular, 0.9F, macros_view.draft.name);
        draw->AddRectFilled({min.x + u(5), min.y + u(1)},
                            {min.x + width - u(5), min.y + u(20) + u(macro_editor_height(macros_view.draft))},
                            theme::m);
        text_mid(draw, Font::regular, 0.9F, min.x + (width - name_w) * 0.5F, min.y + u(10), theme::Z,
                 macros_view.draft.name);
        switch (render_macro_editor(draw, {min.x, min.y + u(20)}, width, macros_view.draft, true)) {
        case MacroEdit::confirm:
            client::macros::add(macros_view.draft);
            macros_view.stage = MacroStage::typing;
            break;
        case MacroEdit::cancel:
            macros_view.stage = MacroStage::typing;
            break;
        default:
            break;
        }
        return u(20) + u(macro_editor_height(macros_view.draft));
    }
    const bool binding = macros_view.stage == MacroStage::binding;
    const float input_h = u(16);
    const ImVec2 field(min.x + u(5), min.y + u(2));
    const float field_w = width - u(10);
    if (binding) {
        draw->AddRectFilled(field, {field.x + field_w, field.y + input_h}, theme::m, u(4));
    }
    draw->AddRect(field, {field.x + field_w, field.y + input_h},
                  ImGui::IsMouseHoveringRect(field, {field.x + field_w, field.y + input_h}) ? theme::y : theme::l, u(4),
                  0, u(0.75F));
    bool submitted = false;
    if (binding) {
        text_mid(draw, Font::regular, 0.8F, field.x + u(4), field.y + input_h * 0.5F, theme::h,
                 tr("Press a key to bind"));
    } else {
        ImGui::PushFont(font(Font::regular), font_size(0.8F));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::Z);
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, theme::h);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {u(4), (input_h - font_size(0.8F)) * 0.5F});
        ImGui::SetCursorScreenPos(field);
        ImGui::SetNextItemWidth(field_w - u(14));
        submitted =
            ImGui::InputTextWithHint("##macro", std::string(tr("Type item name")).c_str(), macros_view.input.data(),
                                     macros_view.input.size(), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        ImGui::PopFont();
    }
    const ImVec2 action(field.x + field_w - u(12), field.y + (input_h - u(10)) * 0.5F);
    const bool clicked = button("macro_next", action, {u(10), u(10)});
    const ImU32 accent = theme::accent().start;
    image_centered(draw, binding ? "newbind" : "newnext", {action.x + u(5), action.y + u(5)}, 7, 7,
                   binding ? accent : (ImGui::IsItemHovered() ? theme::A : theme::W));
    if (binding && clicked) {
        macros_view.stage = MacroStage::typing;
    } else if (!binding && (submitted || clicked)) {
        std::string name(macros_view.input.data());
        name.erase(0, name.find_first_not_of(' '));
        name.erase(name.find_last_not_of(' ') + 1);
        macros_view.input[0] = '\0';
        if (!name.empty() && !client::macros::exists(name)) {
            macros_view.draft = {};
            macros_view.draft.name = std::move(name);
            macros_view.double_click_anim = 0.0F;
            macros_view.stage = MacroStage::binding;
        }
    }
    return u(20);
}

void render_macros_frame() {
    if (!macros_open) {
        return;
    }
    if (macros_view.position.x == 0.0F && macros_view.position.y == 0.0F) {
        macros_view.position = free_frame_position();
        save_frame("macros", macros_view.position, macros_view.collapsed);
    }
    const auto list = client::macros::list();
    if (macros_view.editing >= static_cast<int>(list.size())) {
        macros_view.editing = -1;
    }
    const float width = u(kFrameWidth);
    const float header = u(kFrameHeader);
    const float content = macros_content_height(list);
    const float body = macros_view.collapsed ? 0.0F : frame_body_height(content);
    const float height = header + body + u(2);

    ImGui::PushID("macros_frame");
    begin_frame_window("##frame_macros", macros_view.position, {width, height});
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin(u(macros_view.position.x), u(macros_view.position.y));
    frame_body(draw, origin, {origin.x + width, origin.y + height}, theme::i, 1.5F);
    const ImVec2 icon = scaled_size("newmacros", 3.5F);
    image_scaled(draw, "newmacros", {origin.x + u(6), origin.y + header * 0.5F - icon.y * 0.5F + u(1)}, 3.5F, theme::A);
    text_mid(draw, Font::regular, 0.9F, origin.x + u(6) + icon.x + u(4), origin.y + header * 0.5F + u(1), theme::A,
             tr("Macros"));

    bool changed = false;
    frame_header_input(origin, width, macros_view.position, macros_view.collapsed, 15.5F, &changed);
    const ImVec2 arrow_min(origin.x + width - u(15.5F), origin.y);
    if (button("collapse", arrow_min, {u(13), header})) {
        macros_view.collapsed = !macros_view.collapsed;
        changed = true;
    }
    image_centered(draw, macros_view.collapsed ? "downexpand" : "upcollapse",
                   {arrow_min.x + u(6.5F), origin.y + header * 0.5F + u(0.5F)}, 4.8F, 2.4F,
                   ImGui::IsItemHovered() ? theme::A : theme::W);
    if (changed) {
        save_frame("macros", macros_view.position, macros_view.collapsed);
    }
    if (!macros_view.collapsed) {
        const ImVec2 body_min(origin.x, origin.y + header);
        const ImVec2 body_max(origin.x + width, body_min.y + body);
        const bool dragging = scroll_input(origin, width, height, content, macros_view.scroll);
        draw->PushClipRect(body_min, body_max, true);
        float y = body_min.y - macros_view.scroll;
        y += render_macro_input(draw, {origin.x, y}, width);
        for (std::size_t index = 0; index < list.size(); ++index) {
            const auto& macro = list[index];
            const bool editing = static_cast<int>(index) == macros_view.editing;
            const float row_h = editing ? u(20) + u(macro_editor_height(macros_view.draft)) : u(18);
            ImGui::PushID(static_cast<int>(index) + 1000);
            if (editing) {
                draw->AddRectFilled({origin.x + u(4.5F), y + u(0.5F)},
                                    {origin.x + width - u(4.5F), y + row_h - u(0.5F)}, theme::l);
            }
            draw->AddRectFilled({origin.x + u(5), y + u(1)}, {origin.x + width - u(5), y + row_h - u(1)}, theme::m);
            const ImVec2 dots(origin.x + width - u(15), y);
            const bool dots_clicked = button("dots", dots, {u(10), u(18)});
            image_centered(draw, "settingdots", {dots.x + u(5), y + u(9)}, 2, 8,
                           editing ? theme::A : (ImGui::IsItemHovered() ? theme::A : theme::W));
            float right = dots.x - u(5);
            if (!editing) {
                const std::string_view bound = key_name(macro.bind);
                const float bind_w = std::max(u(14), text_width(Font::regular, 0.75F, bound) + u(6));
                right -= bind_w;
                draw->AddRectFilled({right, y + u(4)}, {right + bind_w, y + u(14)}, theme::l, u(2));
                text_mid(draw, Font::regular, 0.75F, right + u(3), y + u(9), theme::Z, bound);
                right -= u(9);
                image_centered(draw, "newclock", {right + u(4), y + u(9)}, 8, 8, theme::W);
            }
            draw->PushClipRect({origin.x + u(10), y}, {right - u(2), y + u(18)}, true);
            text_mid(draw, Font::regular, 0.9F, origin.x + u(10), y + u(9), theme::Z, macro.name);
            draw->PopClipRect();
            if (dots_clicked) {
                if (editing) {
                    client::macros::update(index, macros_view.draft);
                    macros_view.editing = -1;
                } else {
                    macros_view.editing = static_cast<int>(index);
                    macros_view.draft = macro;
                    macros_view.double_click_anim = macro.double_click ? 1.0F : 0.0F;
                }
            } else if (editing) {
                const MacroEdit edit =
                    render_macro_editor(draw, {origin.x, y + u(20)}, width, macros_view.draft, false);
                if (edit == MacroEdit::confirm) {
                    client::macros::update(index, macros_view.draft);
                    macros_view.editing = -1;
                } else if (edit == MacroEdit::cancel) {
                    macros_view.editing = -1;
                } else if (edit == MacroEdit::remove) {
                    client::macros::remove(index);
                    macros_view.editing = -1;
                }
            }
            ImGui::PopID();
            y += row_h;
            if (macros_view.editing == -1 && editing) {
                break;
            }
        }
        draw->PopClipRect();
        scroll_draw(draw, origin, width, height, content, macros_view.scroll, dragging, macros_view.scroll_hover);
    }
    ImGui::End();
    ImGui::PopID();
    frame_bounds.push_back({macros_view.position.x, macros_view.position.y, kFrameWidth, height / unit()});
}

// ---- profiles ----

std::string_view profile_bind_label(int key) {
    return key == 0 ? std::string_view("") : key_name(key);
}

void draw_hide_glyph(ImDrawList* draw, ImVec2 center, ImU32 color) {
    const float r = u(2.6F);
    draw->PathArcTo({center.x, center.y + r * 0.9F}, r * 1.6F, IM_PI * 1.2F, IM_PI * 1.8F, 12);
    draw->PathStroke(color, 0, u(0.8F));
    draw->PathArcTo({center.x, center.y - r * 0.9F}, r * 1.6F, IM_PI * 0.2F, IM_PI * 0.8F, 12);
    draw->PathStroke(color, 0, u(0.8F));
    draw->AddCircleFilled(center, u(0.9F), color, 12);
    draw->AddLine({center.x - r * 1.2F, center.y + r * 1.2F}, {center.x + r * 1.2F, center.y - r * 1.2F}, color,
                  u(0.8F));
}

void draw_rearrange_glyph(ImDrawList* draw, ImVec2 center, ImU32 color) {
    for (int line = -1; line <= 1; ++line) {
        const float y = center.y + u(1.8F) * static_cast<float>(line);
        draw->AddLine({center.x - u(2.5F), y}, {center.x + u(2.5F), y}, color, u(0.75F));
    }
}

void set_profile_status(std::string_view id, std::string_view status, bool expires) {
    profiles_view.status_id = std::string(id);
    profiles_view.status = std::string(status);
    profiles_view.status_until = expires ? ImGui::GetTime() + 2.0 : 0.0;
}

std::string_view profile_status(std::string_view id) {
    if (profiles_view.status_id != id) {
        return {};
    }
    if (profiles_view.capturing == id) {
        return tr("PRESS A KEY TO BIND");
    }
    if (profiles_view.status_until > 0.0 && ImGui::GetTime() > profiles_view.status_until) {
        profiles_view.status_id.clear();
        return {};
    }
    return profiles_view.status;
}

// a rounded name field like the friends one; true when submitted
bool profile_name_input(ImDrawList* draw, const char* id, ImVec2 field, float field_w, std::string_view hint,
                        bool focus) {
    const float input_h = u(16);
    draw->AddRect(field, {field.x + field_w, field.y + input_h},
                  ImGui::IsMouseHoveringRect(field, {field.x + field_w, field.y + input_h}) ? theme::y : theme::l, u(4),
                  0, u(0.75F));
    ImGui::PushFont(font(Font::regular), font_size(0.8F));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::Z);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, theme::h);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {u(4), (input_h - font_size(0.8F)) * 0.5F});
    ImGui::SetCursorScreenPos(field);
    ImGui::SetNextItemWidth(field_w - u(14));
    if (focus) {
        ImGui::SetKeyboardFocusHere();
    }
    const bool submitted =
        ImGui::InputTextWithHint(id, std::string(hint).c_str(), profiles_view.name.data(),
                                 std::min(profiles_view.name.size(), client::profiles::kMaxName + 1),
                                 ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    ImGui::PopFont();
    const ImVec2 action(field.x + field_w - u(12), field.y + (input_h - u(10)) * 0.5F);
    const bool clicked = button("name_next", action, {u(10), u(10)});
    image_centered(draw, "newnext", {action.x + u(5), action.y + u(5)}, 7, 7,
                   ImGui::IsItemHovered() ? theme::A : theme::W);
    return submitted || clicked;
}

std::string profile_modules_tooltip(std::string_view id) {
    std::string text(tr("Click to re-enable the saved states of modules"));
    text += '\n';
    text += tr("Alternatively, right click the profile to do this");
    text += "\n\n";
    const auto modules = client::profiles::enabled_modules(id);
    if (modules.empty()) {
        text += tr("This profile has no modules saved");
        return text;
    }
    text += tr("This will re-enable these modules:");
    std::string line;
    for (std::size_t index = 0; index < modules.size(); ++index) {
        line += modules[index];
        if (index + 1 < modules.size()) {
            line += ", ";
        }
        if (text_width(Font::regular, 0.8F, line) > u(150) || index + 1 == modules.size()) {
            text += '\n';
            text += line;
            line.clear();
        }
    }
    return text;
}

float profile_modules_height(std::string_view id) {
    return u(12) * static_cast<float>(std::max<std::size_t>(1, client::profiles::enabled_modules(id).size())) + u(4);
}

// the modules the profile switches on
float render_profile_modules(ImDrawList* draw, ImVec2 min, float width, std::string_view id) {
    const auto modules = client::profiles::enabled_modules(id);
    float y = min.y + u(2);
    if (modules.empty()) {
        text_mid(draw, Font::regular, 0.75F, min.x + u(10), y + u(6), theme::h, tr("This profile has no modules saved"));
        return u(16);
    }
    for (const auto& name : modules) {
        draw->AddRectFilled({min.x + u(10), y + u(4.5F)}, {min.x + u(13), y + u(7.5F)}, theme::accent().start, u(1));
        draw->PushClipRect({min.x, y}, {min.x + width - u(6), y + u(12)}, true);
        text_mid(draw, Font::regular, 0.75F, min.x + u(17), y + u(6), theme::Z, name);
        draw->PopClipRect();
        y += u(12);
    }
    return y + u(2) - min.y;
}

// Enable modules plus the trash can; returns true once the profile is gone
bool render_profile_actions(ImDrawList* draw, ImVec2 min, float width, std::string_view id) {
    const float h = u(16);
    const float column = (width - u(21)) / 4.0F;
    const ImVec2 load(min.x + u(10), min.y);
    const float load_w = column * 3.0F;
    bool right = false;
    if (button("enable_modules", load, {load_w, h}, &right)) {
        client::profiles::enable_modules(id);
    }
    const bool load_hovered = ImGui::IsItemHovered();
    draw->AddRectFilled(load, {load.x + load_w, load.y + h}, load_hovered ? theme::l : theme::m, u(2));
    draw->AddRect(load, {load.x + load_w, load.y + h}, theme::l, u(2), 0, u(1));
    const std::string_view label = tr("Enable modules");
    text_mid(draw, Font::regular, 0.8F, load.x + (load_w - text_width(Font::regular, 0.8F, label)) * 0.5F,
             load.y + h * 0.5F, load_hovered ? theme::white : theme::A, label);
    if (load_hovered) {
        tooltip(profile_modules_tooltip(id));
    }

    const bool selected = client::profiles::is_active(id);
    const ImVec2 trash(load.x + load_w + u(2), min.y);
    const bool removed = button("remove_profile", trash, {column, h});
    const bool trash_hovered = ImGui::IsItemHovered();
    const ImU32 red = IM_COL32(230, 70, 70, 255);
    draw->AddRectFilled(trash, {trash.x + column, trash.y + h},
                        trash_hovered && !selected ? theme::lerp(theme::m, red, 0.35F) : theme::m, u(2));
    draw->AddRect(trash, {trash.x + column, trash.y + h}, theme::l, u(2), 0, u(1));
    image_centered(draw, "newtrash", {trash.x + column * 0.5F, trash.y + h * 0.5F}, 7, 7,
                   selected ? theme::h : (trash_hovered ? theme::white : theme::W));
    if (trash_hovered) {
        tooltip(tr(selected ? "You cannot delete your selected profile" : "Delete this profile"));
    }
    if (removed && !selected) {
        client::profiles::remove(id);
        return true;
    }
    return false;
}

void close_profile_popup() {
    if (profiles_view.popup == ProfilePopup::create) {
        client::profiles::discard_draft();
    }
    profiles_view.popup = ProfilePopup::none;
    profiles_view.popup_id.clear();
    profiles_view.renaming = false;
}

void open_profile_create() {
    client::profiles::begin_draft();
    profiles_view.popup = ProfilePopup::create;
    profiles_view.popup_id = client::profiles::active().id;
    profiles_view.name[0] = '\0';
    profiles_view.focus = true;
}

void open_profile_settings(std::string_view id) {
    profiles_view.popup = ProfilePopup::settings;
    profiles_view.popup_id = std::string(id);
    profiles_view.renaming = false;
}

// the list the frame shows: hidden ones only while editing them
std::vector<client::profiles::Profile> shown_profiles() {
    auto list = client::profiles::list();
    if (!profiles_view.editing) {
        std::erase_if(list, [](const auto& entry) { return !entry.visible && !client::profiles::is_active(entry.id); });
    }
    return list;
}

float profile_rows_height() {
    return u(18) * static_cast<float>(shown_profiles().size());
}

void render_profile_row(ImDrawList* draw, const client::profiles::Profile& entry, ImVec2 row, float width) {
    const float row_h = u(18);
    const bool active = client::profiles::is_active(entry.id);
    const ImU32 accent = theme::accent().start;
    const ImU32 fill = active ? accent : theme::m;
    const float mid = row.y + row_h * 0.5F;

    if (profiles_view.editing) {
        const ImVec2 check(row.x + u(5), row.y + u(1));
        if (button("visible", check, {u(15), row_h - u(2)})) {
            client::profiles::set_visible(entry.id, !entry.visible);
        }
        const ImVec2 handle(check.x + u(15), row.y);
        button("rearrange", handle, {u(12), row_h});
        if (ImGui::IsItemActivated()) {
            profiles_view.dragging = entry.id;
        }
        const bool handle_hovered = ImGui::IsItemHovered() || profiles_view.dragging == entry.id;
        draw->AddRectFilled({row.x + u(5), row.y + u(1)}, {row.x + width - u(5), row.y + row_h - u(1)}, fill);
        draw->AddRectFilled({row.x + u(4.8F), row.y + u(0.6F)}, {handle.x + u(12), row.y + row_h - u(1)}, theme::r);
        const ImVec2 box_center(check.x + u(7.5F), mid);
        const ImU32 tick = active ? theme::lerp(accent, theme::rgb(0, 0, 0), 0.5F) : accent;
        const float box = u(2.75F);
        if (entry.visible || active) {
            draw->AddRectFilled({box_center.x - box, box_center.y - box}, {box_center.x + box, box_center.y + box}, tick);
            draw->AddRectFilled({box_center.x - box + u(0.5F), box_center.y - box + u(0.5F)},
                                {box_center.x + box - u(0.5F), box_center.y + box - u(0.5F)}, theme::r);
            draw->AddRectFilled({box_center.x - box + u(1), box_center.y - box + u(1)},
                                {box_center.x + box - u(1), box_center.y + box - u(1)}, tick);
        } else {
            draw->AddRectFilled({box_center.x - box, box_center.y - box}, {box_center.x + box, box_center.y + box},
                                theme::l);
            draw->AddRectFilled({box_center.x - box + u(0.5F), box_center.y - box + u(0.5F)},
                                {box_center.x + box - u(0.5F), box_center.y + box - u(0.5F)}, theme::r);
        }
        draw_rearrange_glyph(draw, {handle.x + u(6), mid}, handle_hovered ? theme::A : theme::W);
        draw->PushClipRect({handle.x + u(15), row.y}, {row.x + width - u(8), row.y + row_h}, true);
        text_mid(draw, Font::regular, 0.9F, handle.x + u(15), mid, active ? theme::white : theme::h, entry.name);
        draw->PopClipRect();
        return;
    }

    const ImVec2 dots(row.x + width - u(15), row.y + u(3));
    const bool dots_clicked = button("dots", dots, {u(8.5F), u(12)});
    const bool dots_hovered = ImGui::IsItemHovered();

    const bool capturing = profiles_view.capturing == entry.id;
    const bool row_hovered = ImGui::IsMouseHoveringRect(row, {row.x + width, row.y + row_h}) && ImGui::IsWindowHovered();
    const bool show_bind = entry.bind != 0 || (row_hovered && !dots_hovered) || capturing;
    const std::string_view bound = capturing ? std::string_view("...") : profile_bind_label(entry.bind);
    const float chip_w = show_bind ? std::max(u(10), text_width(Font::regular, 0.75F, bound) + u(6)) : 0.0F;
    const ImVec2 chip(dots.x - u(5) - chip_w, row.y + u(4));
    bool chip_clicked = false;
    if (show_bind && !touch_input()) {
        chip_clicked = button("bind", chip, {chip_w, u(10)});
    }
    const bool chip_hovered = show_bind && ImGui::IsMouseHoveringRect(chip, {chip.x + chip_w, chip.y + u(10)});

    bool right = false;
    const bool clicked = !dots_hovered && !chip_hovered &&
        button("row", {row.x + u(5), row.y}, {width - u(10), row_h}, &right);

    if (row_hovered && !dots_hovered) {
        draw->AddRectFilled({row.x + u(4.5F), row.y + u(0.5F)}, {row.x + width - u(4.5F), row.y + row_h - u(0.5F)},
                            theme::l);
    }
    draw->AddRectFilled({row.x + u(5), row.y + u(1)}, {row.x + width - u(5), row.y + row_h - u(1)}, fill);

    const ImU32 active_text = active ? theme::white : theme::h;
    const std::string_view status = profile_status(entry.id);
    const float name_right = show_bind ? chip.x - u(3) : dots.x - u(2);
    draw->PushClipRect({row.x + u(10), row.y}, {name_right, row.y + row_h}, true);
    if (!status.empty()) {
        text_mid(draw, Font::regular, 0.75F, row.x + u(10), mid, row_hovered && active ? active_text : theme::A,
                 status);
    } else {
        text_mid(draw, Font::regular, 0.9F, row.x + u(10), mid,
                 row_hovered && !active ? theme::Z : active_text, entry.name);
    }
    draw->PopClipRect();

    if (show_bind) {
        const bool light = active;
        draw->AddRectFilled(chip, {chip.x + chip_w, chip.y + u(10)},
                            light ? theme::rgb(0, 0, 0, chip_hovered ? 90 : 60) : (chip_hovered ? theme::y : theme::l),
                            u(2));
        if (bound.empty()) {
            image_centered(draw, "newbind", {chip.x + chip_w * 0.5F, chip.y + u(5)}, 6, 6,
                           light ? theme::white : theme::W);
        } else {
            text_mid(draw, Font::regular, 0.75F, chip.x + u(3), chip.y + u(5), light ? theme::white : theme::Z, bound);
        }
        if (chip_hovered) {
            tooltip(tr("Click to bind"));
        }
    }

    const ImU32 dots_color = active ? active_text : (dots_hovered ? theme::f : theme::W);
    if (dots_hovered) {
        draw->AddRectFilled(dots, {dots.x + u(8.5F), dots.y + u(12)},
                            active ? theme::rgb(0, 0, 0, 70) : theme::rgb(255, 255, 255, 40), u(2));
    }
    image_centered(draw, "settingdots", {dots.x + u(4.25F), dots.y + u(6)}, 2, 8, dots_color);

    if (chip_clicked) {
        profiles_view.capturing = capturing ? std::string() : entry.id;
        set_profile_status(entry.id, {}, false);
    } else if (dots_clicked) {
        open_profile_settings(entry.id);
    } else if (clicked) {
        client::profiles::select(entry.id);
    } else if (right) {
        client::profiles::enable_modules(entry.id);
    }
}

// list rows; the dragged one follows the mouse and the others make room for it
float render_profile_rows(ImDrawList* draw, ImVec2 min, float width) {
    const auto list = shown_profiles();
    const float row_h = u(18);
    if (!profiles_view.dragging.empty() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const float slot = std::floor((ImGui::GetMousePos().y - min.y) / row_h);
        const auto index = static_cast<std::size_t>(std::clamp(slot, 0.0F, static_cast<float>(list.size()) - 1.0F));
        client::profiles::move(profiles_view.dragging, index);
        profiles_view.dragging.clear();
    }
    std::size_t drop = list.size();
    if (!profiles_view.dragging.empty()) {
        const float slot = std::floor((ImGui::GetMousePos().y - min.y) / row_h);
        drop = static_cast<std::size_t>(std::clamp(slot, 0.0F, static_cast<float>(list.size()) - 1.0F));
    }
    std::size_t slot = 0;
    const client::profiles::Profile* dragged = nullptr;
    for (std::size_t index = 0; index < list.size(); ++index) {
        const auto& entry = list[index];
        if (entry.id == profiles_view.dragging) {
            dragged = &entry;
            continue;
        }
        if (slot == drop) {
            ++slot;
        }
        ImGui::PushID(entry.id.c_str());
        render_profile_row(draw, entry, {min.x, min.y + row_h * static_cast<float>(slot)}, width);
        ImGui::PopID();
        ++slot;
    }
    if (dragged != nullptr) {
        const float y = std::clamp(ImGui::GetMousePos().y - row_h * 0.5F, min.y,
                                   min.y + row_h * static_cast<float>(list.size() - 1));
        ImGui::PushID(dragged->id.c_str());
        render_profile_row(draw, *dragged, {min.x, y}, width);
        ImGui::PopID();
    }
    return row_h * static_cast<float>(list.size());
}

float profile_settings_rows(ImDrawList* draw, ImVec2 min, float width, bool frames_toggle) {
    float y = min.y;
    bool auto_load = client::profiles::auto_load();
    ImGui::PushID("profile_settings");
    if (widgets::toggle(draw, tr("Auto-load module states"), auto_load, profiles_view.anim[0], {min.x, y}, width,
                        theme::i)) {
        client::profiles::set_auto_load(auto_load);
    }
    describe_row(30, "Automatically enable saved module states upon loading, and when selecting profiles", {min.x, y},
                 width, widgets::toggle_height);
    y += u(widgets::toggle_height);
    if (frames_toggle) {
        bool frames = client::profiles::frames_per_profile();
        ImGui::PushID(1);
        if (widgets::toggle(draw, tr("Frame positions per profile"), frames, profiles_view.anim[1], {min.x, y}, width,
                            theme::i)) {
            client::profiles::set_frames_per_profile(frames);
        }
        ImGui::PopID();
        describe_row(31, "Saves the positions of your GUI frames per profile", {min.x, y}, width,
                     widgets::toggle_height);
        y += u(widgets::toggle_height);
    }
    ImGui::PopID();
    return y - min.y;
}

// CREATE NEW, the accent action under the toggles
float render_profile_create_row(ImDrawList* draw, ImVec2 min) {
    const ImU32 accent = theme::accent().start;
    const std::string label = [] {
        std::string text(tr("Create new"));
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return text;
    }();
    const float w = u(8 * 0.8F) + text_width(Font::regular, 0.7F, label) + u(13.75F);
    const ImVec2 at(min.x + u(5), min.y);
    if (button("create_profile", at, {w, u(14.5F)})) {
        open_profile_create();
    }
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) {
        draw->AddRectFilled(at, {at.x + w, at.y + u(14.5F)}, accent);
        tooltip(tr("Create a new profile"));
    }
    const ImU32 tint = hovered ? theme::white : accent;
    image_centered(draw, "newadd", {at.x + u(2) + u(3.2F) + u(2), at.y + u(7.25F)}, 6.4F, 6.4F, tint);
    text_mid(draw, Font::regular, 0.7F, at.x + u(2) + u(6.4F) + u(5.3F), at.y + u(7.25F), tint, label);
    return u(20);
}

float profiles_content_height() {
    if (profiles_view.popup == ProfilePopup::create) {
        return u(22.5F) + profile_modules_height(profiles_view.popup_id) + u(4);
    }
    if (profiles_view.popup == ProfilePopup::settings) {
        return u(26) + u(25) + u(2) + profile_modules_height(profiles_view.popup_id) + u(4);
    }
    return u(widgets::toggle_height * 2.0F) + u(5) + u(20) + profile_rows_height() + u(2);
}

void render_profile_create_popup(ImDrawList* draw, ImVec2 min, float width) {
    const bool focus = profiles_view.focus;
    profiles_view.focus = false;
    if (profile_name_input(draw, "##profile_name", {min.x + u(5), min.y + u(3)}, width - u(10), tr("Type name"),
                           focus)) {
        if (client::profiles::commit_draft(profiles_view.name.data())) {
            profiles_view.popup = ProfilePopup::none;
            profiles_view.popup_id.clear();
        } else {
            profiles_view.name[0] = '\0';
        }
        return;
    }
    render_profile_modules(draw, {min.x, min.y + u(22.5F)}, width, profiles_view.popup_id);
}

void render_profile_settings_popup(ImDrawList* draw, ImVec2 min, float width) {
    const std::string id = profiles_view.popup_id;
    std::string name;
    for (const auto& entry : client::profiles::list()) {
        if (entry.id == id) {
            name = entry.name;
        }
    }
    if (name.empty()) {
        close_profile_popup();
        return;
    }
    const float mid = min.y + u(13);
    if (profiles_view.renaming) {
        const bool focus = profiles_view.focus;
        profiles_view.focus = false;
        if (profile_name_input(draw, "##profile_rename", {min.x + u(5), min.y + u(5)}, width - u(10), name, focus)) {
            client::profiles::rename(id, profiles_view.name.data());
            profiles_view.renaming = false;
        }
    } else {
        const float name_w = std::min(text_width(Font::regular, 0.9F, name), width - u(25));
        const float name_x = min.x + (width - name_w) * 0.5F;
        draw->PushClipRect({name_x, min.y}, {name_x + name_w, min.y + u(26)}, true);
        text_mid(draw, Font::regular, 0.9F, name_x, mid, theme::A, name);
        draw->PopClipRect();
        if (ImGui::IsMouseHoveringRect(min, {min.x + width, min.y + u(26)})) {
            const ImVec2 pencil(name_x - u(9), mid - u(3));
            if (button("rename", pencil, {u(6), u(6)})) {
                profiles_view.renaming = true;
                profiles_view.focus = true;
                std::snprintf(profiles_view.name.data(), profiles_view.name.size(), "%s", name.c_str());
            }
            image_centered(draw, "newedit", {pencil.x + u(3), pencil.y + u(3)}, 5, 5,
                           ImGui::IsItemHovered() ? theme::A : theme::W);
        }
    }
    if (render_profile_actions(draw, {min.x, min.y + u(26) + u(5)}, width, id)) {
        close_profile_popup();
        return;
    }
    render_profile_modules(draw, {min.x, min.y + u(26) + u(25) + u(2)}, width, id);
}

void render_profiles_frame() {
    if (!profiles_open) {
        if (profiles_view.popup != ProfilePopup::none) {
            close_profile_popup();
        }
        return;
    }
    if (profiles_view.position.x == 0.0F && profiles_view.position.y == 0.0F) {
        profiles_view.position = free_frame_position();
        save_frame("profiles", profiles_view.position, profiles_view.collapsed);
    }
    const float width = u(kFrameWidth);
    const float header = u(kFrameHeader);
    const float content = profiles_content_height();
    const float body = profiles_view.collapsed ? 0.0F : frame_body_height(content);
    const float height = header + body + u(2);
    const bool popup = profiles_view.popup != ProfilePopup::none;

    ImGui::PushID("profiles_frame");
    begin_frame_window("##frame_profiles", profiles_view.position, {width, height});
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin(u(profiles_view.position.x), u(profiles_view.position.y));
    frame_body(draw, origin, {origin.x + width, origin.y + height}, theme::i, 1.5F);

    const float header_mid = origin.y + header * 0.5F + u(1);
    float title_x = origin.x + u(6);
    std::string_view title = tr("Profiles");
    if (popup) {
        const ImVec2 back(origin.x + u(4), origin.y);
        if (button("back", back, {u(10), header})) {
            close_profile_popup();
        }
        image_centered(draw, "moduleback", {back.x + u(5), header_mid}, 6, 6,
                       ImGui::IsItemHovered() ? theme::white : theme::A);
        title_x = back.x + u(13);
        if (profiles_view.popup == ProfilePopup::create) {
            title = tr("New Profile");
        }
    } else {
        const ImVec2 icon = scaled_size("newprofiles", 3.5F);
        image_scaled(draw, "newprofiles", {origin.x + u(6), header_mid - icon.y * 0.5F}, 3.5F, theme::A);
        title_x = origin.x + u(6) + icon.x + u(4);
    }
    text_mid(draw, Font::regular, 0.9F, title_x, header_mid, theme::A, title);

    bool changed = false;
    frame_header_input(origin, width, profiles_view.position, profiles_view.collapsed, popup ? 15.5F : 44.0F,
                       &changed);
    if (!popup) {
        if (profiles_view.editing) {
            const std::string_view done = tr("Done");
            const float done_w = text_width(Font::regular, 0.8F, done);
            const ImVec2 at(origin.x + width - u(26) - done_w * 0.5F - u(4), origin.y);
            if (button("done", at, {done_w + u(8), header})) {
                profiles_view.editing = false;
                profiles_view.dragging.clear();
            }
            text_mid(draw, Font::regular, 0.8F, at.x + u(4), header_mid, ImGui::IsItemHovered() ? theme::white : theme::A,
                     done);
        } else {
            int hidden = 0;
            for (const auto& entry : client::profiles::list()) {
                hidden += entry.visible ? 0 : 1;
            }
            const ImVec2 at(origin.x + width - u(44), origin.y);
            if (button("edit_hidden", at, {u(14), header})) {
                profiles_view.editing = true;
                profiles_view.capturing.clear();
            }
            const bool hovered = ImGui::IsItemHovered();
            if (hovered) {
                tooltip(tr("Edit hidden profiles"));
            }
            const ImU32 tint = hovered ? theme::A : theme::W;
            if (hidden > 0) {
                const std::string count = std::to_string(hidden);
                text_mid(draw, Font::regular, 0.9F, at.x - u(1.25F) - text_width(Font::regular, 0.9F, count) * 0.5F,
                         header_mid, theme::W, count);
                draw_hide_glyph(draw, {at.x + u(8), header_mid}, tint);
            } else {
                image_centered(draw, "newedit", {at.x + u(7), header_mid}, 5.6F, 5.6F, tint);
            }
        }
    }
    const ImVec2 arrow_min(origin.x + width - u(15.5F), origin.y);
    if (button("collapse", arrow_min, {u(13), header})) {
        profiles_view.collapsed = !profiles_view.collapsed;
        changed = true;
    }
    image_centered(draw, profiles_view.collapsed ? "downexpand" : "upcollapse",
                   {arrow_min.x + u(6.5F), origin.y + header * 0.5F + u(0.5F)}, 4.8F, 2.4F,
                   ImGui::IsItemHovered() ? theme::A : theme::W);
    if (changed) {
        save_frame("profiles", profiles_view.position, profiles_view.collapsed);
    }

    if (!profiles_view.collapsed) {
        const ImVec2 body_min(origin.x, origin.y + header);
        const ImVec2 body_max(origin.x + width, body_min.y + body);
        const bool dragging = profiles_view.dragging.empty() &&
            scroll_input(origin, width, height, content, profiles_view.scroll);
        draw->PushClipRect(body_min, body_max, true);
        float y = body_min.y - profiles_view.scroll;
        if (profiles_view.popup == ProfilePopup::create) {
            render_profile_create_popup(draw, {origin.x, y}, width);
        } else if (profiles_view.popup == ProfilePopup::settings) {
            render_profile_settings_popup(draw, {origin.x, y}, width);
        } else {
            y += profile_settings_rows(draw, {origin.x, y}, width, true);
            y += u(5);
            y += render_profile_create_row(draw, {origin.x, y});
            render_profile_rows(draw, {origin.x, y}, width);
        }
        draw->PopClipRect();
        scroll_draw(draw, origin, width, height, content, profiles_view.scroll, dragging, profiles_view.scroll_hover);
    }
    ImGui::End();
    ImGui::PopID();
    frame_bounds.push_back({profiles_view.position.x, profiles_view.position.y, kFrameWidth, height / unit()});
}

// small filled text button for the legit page
bool legit_profile_button(ImDrawList* draw, const char* id, ImVec2 at, ImVec2 size, std::string_view label,
                          ImU32 fill, bool enabled, std::string_view icon = {}) {
    const bool pressed = button(id, at, size) && enabled;
    const bool hovered = ImGui::IsItemHovered() && enabled;
    draw->AddRectFilled(at, {at.x + size.x, at.y + size.y},
                        enabled ? (hovered ? theme::lerp(fill, theme::white, 0.12F) : fill) : theme::m, u(2));
    const float icon_w = icon.empty() ? 0.0F : u(8);
    const float label_w = text_width(Font::bold, 0.625F, label);
    const float x = at.x + (size.x - label_w - icon_w) * 0.5F;
    const ImU32 tint = enabled ? theme::white : theme::h;
    if (!icon.empty()) {
        image_centered(draw, icon, {x + u(3), at.y + size.y * 0.5F}, 6, 6, tint);
    }
    text_mid(draw, Font::bold, 0.625F, x + icon_w, at.y + size.y * 0.5F, tint, label);
    return pressed;
}

void render_legit_profiles(ImDrawList* draw, ImVec2 origin, ImVec2 end) {
    const ImU32 accent = theme::accent().start;
    const ImVec2 side(origin.x, origin.y + u(40));
    // keep creation below the title; both cannot fit on the sidebar's header row
    const ImVec2 create_at(side.x + u(6), side.y + u(25));
    if (legit_profile_button(draw, "new_profile", create_at, {u(104 - 12), u(16)}, tr("NEW PROFILE"), accent,
                             !client::profiles::drafting(), "newadd")) {
        open_profile_create();
        legit_profiles.settings = false;
        legit_profiles.shown.clear();
    }
    const ImVec2 gear(side.x + u(104) - u(8) - u(10), side.y + u(8));
    if (button("profile_gear", gear, {u(10), u(10)})) {
        legit_profiles.settings = !legit_profiles.settings;
    }
    image_centered(draw, "newsettings", {gear.x + u(5), gear.y + u(5)}, 6, 6,
                   legit_profiles.settings || ImGui::IsItemHovered() ? theme::A : theme::W);

    // the cards
    const float list_x = side.x + u(6);
    const float list_w = u(104 - 12);
    float y = create_at.y + u(22);
    const ImVec2 list_min(list_x, y);
    const ImVec2 list_max(list_x + list_w, end.y - u(6));
    draw->PushClipRect(list_min, list_max, true);
    y -= legit_profiles.scroll;
    const auto list = client::profiles::list();
    const auto active = client::profiles::active();
    for (const auto& entry : list) {
        const bool is_active = entry.id == active.id;
        const bool selected = entry.id == legit_profiles.shown;
        const ImVec2 card(list_x, y);
        ImGui::PushID(entry.id.c_str());
        const ImVec2 dots(card.x + list_w - u(12), card.y + u(4));
        const bool dots_clicked = button("dots", dots, {u(8), u(12)});
        const bool dots_hovered = ImGui::IsItemHovered();
        bool right = false;
        const bool clicked = !dots_hovered && button("card", card, {list_w, u(20)}, &right);
        const bool hovered = ImGui::IsItemHovered() || dots_hovered;
        ImGui::PopID();
        // another card's details dim the rest
        const bool dimmed = !legit_profiles.shown.empty() && !selected;
        ImU32 fill = is_active ? accent : (hovered ? theme::rgb(255, 255, 255, 12) : theme::rgb(255, 255, 255, 5));
        if (dimmed) {
            fill = theme::lerp(fill, theme::rgb(0, 0, 0, 0), 0.6F);
        }
        draw->AddRectFilled(card, {card.x + list_w, card.y + u(20)}, fill, u(3));
        if (selected) {
            draw->AddRect(card, {card.x + list_w, card.y + u(20)}, theme::white, u(3), 0, u(0.75F));
        }
        const ImU32 text_color = is_active ? theme::white : (hovered ? theme::Z : theme::h);
        const std::string_view bound = profile_bind_label(entry.bind);
        float name_right = dots.x - u(2);
        if (!bound.empty()) {
            const float chip_w = text_width(Font::regular, 0.65F, bound) + u(6);
            name_right -= chip_w + u(2);
            draw->AddRectFilled({name_right + u(2), card.y + u(5)}, {name_right + u(2) + chip_w, card.y + u(15)},
                                is_active ? theme::rgb(0, 0, 0, 60) : theme::l, u(2));
            text_mid(draw, Font::regular, 0.65F, name_right + u(5), card.y + u(10), text_color, bound);
        }
        draw->PushClipRect({card.x + u(6), card.y}, {name_right, card.y + u(20)}, true);
        text_mid(draw, Font::regular, 0.8F, card.x + u(6), card.y + u(10), text_color, entry.name);
        draw->PopClipRect();
        image_centered(draw, "settingdots", {dots.x + u(4), dots.y + u(6)}, 2, 7,
                       is_active ? theme::white : (dots_hovered ? theme::A : theme::W));
        if (dots_clicked && !client::profiles::drafting()) {
            legit_profiles.shown = selected ? std::string() : entry.id;
            legit_profiles.settings = false;
        } else if (clicked && !client::profiles::drafting()) {
            client::profiles::select(entry.id);
        } else if (right) {
            client::profiles::enable_modules(entry.id);
        }
        y += u(23);
    }
    if (client::profiles::drafting()) {
        const ImVec2 card(list_x, y);
        draw->AddRectFilled(card, {card.x + list_w, card.y + u(20)}, theme::rgb(255, 255, 255, 5), u(3));
        draw->AddRect(card, {card.x + list_w, card.y + u(20)}, accent, u(3), 0, u(0.75F));
        const std::string_view name =
            profiles_view.name[0] == '\0' ? tr("New Profile") : std::string_view(profiles_view.name.data());
        draw->PushClipRect({card.x + u(6), card.y}, {card.x + list_w - u(6), card.y + u(20)}, true);
        text_mid(draw, Font::regular, 0.8F, card.x + u(6), card.y + u(10), theme::Z, name);
        draw->PopClipRect();
        y += u(23);
    }
    draw->PopClipRect();
    const float content = y + legit_profiles.scroll - list_min.y;
    if (ImGui::IsMouseHoveringRect(list_min, list_max)) {
        legit_profiles.scroll -= ImGui::GetIO().MouseWheel * u(10);
    }
    widgets::touch_scroll(list_min, list_max, legit_profiles.scroll);
    legit_profiles.scroll = std::clamp(legit_profiles.scroll, 0.0F, std::max(0.0F, content - (list_max.y - list_min.y)));

    draw->AddRectFilled({origin.x + u(104), origin.y + u(40)}, {origin.x + u(104.5F), end.y}, theme::k);

    // the right side: creating, the settings, a card's details or the active profile
    const ImVec2 area(origin.x + u(110), origin.y + u(46));
    const float area_w = end.x - u(6) - area.x;
    if (client::profiles::drafting()) {
        const bool focus = profiles_view.focus;
        profiles_view.focus = false;
        bool create = profile_name_input(draw, "##legit_profile_name", {area.x, area.y}, area_w, tr("Type name"),
                                         focus);
        const float buttons_y = end.y - u(6) - u(14);
        draw->PushClipRect({area.x, area.y + u(20)}, {area.x + area_w, buttons_y - u(4)}, true);
        render_profile_modules(draw, {area.x - u(6), area.y + u(20)}, area_w, client::profiles::active().id);
        draw->PopClipRect();
        const bool named = std::string_view(profiles_view.name.data()).find_first_not_of(' ') != std::string_view::npos;
        const ImVec2 create_button(area.x + area_w - u(35.5F), buttons_y);
        create = legit_profile_button(draw, "create", create_button, {u(35.5F), u(14)}, tr("CREATE"), accent, named) ||
            (create && named);
        if (legit_profile_button(draw, "cancel", {create_button.x - u(4) - u(35.5F), buttons_y}, {u(35.5F), u(14)},
                                 tr("CANCEL"), theme::l, true)) {
            close_profile_popup();
            return;
        }
        if (create && client::profiles::commit_draft(profiles_view.name.data())) {
            profiles_view.popup = ProfilePopup::none;
            profiles_view.popup_id.clear();
        }
        return;
    }
    if (legit_profiles.settings) {
        text(draw, Font::bold, 0.85F, {area.x, area.y}, theme::A, tr("Settings"));
        profile_settings_rows(draw, {area.x - u(4), area.y + u(14)}, area_w + u(4), false);
        return;
    }
    std::string id = legit_profiles.shown;
    std::string name;
    for (const auto& entry : list) {
        if (entry.id == id) {
            name = entry.name;
        }
    }
    if (name.empty()) {
        legit_profiles.shown.clear();
        id = active.id;
        name = active.name;
    }
    text(draw, Font::bold, 1.0F, {area.x, area.y}, theme::A, name);
    const std::string_view bound = profile_bind_label(client::profiles::active().id == id ? active.bind : [&] {
        for (const auto& entry : list) {
            if (entry.id == id) {
                return entry.bind;
            }
        }
        return 0;
    }());
    const float name_w = text_width(Font::bold, 1.0F, name);
    const ImVec2 chip(area.x + name_w + u(5), area.y + u(1));
    const bool capturing = profiles_view.capturing == id;
    const std::string_view chip_text = capturing ? std::string_view("...") : bound;
    const float chip_w = chip_text.empty() ? u(12) : text_width(Font::regular, 0.7F, chip_text) + u(6);
    if (!touch_input()) {
        if (button("legit_profile_bind", chip, {chip_w, u(10)})) {
            profiles_view.capturing = capturing ? std::string() : id;
        }
        const bool hovered = ImGui::IsItemHovered();
        draw->AddRectFilled(chip, {chip.x + chip_w, chip.y + u(10)}, hovered ? theme::y : theme::l, u(2));
        if (chip_text.empty()) {
            image_centered(draw, "newbind", {chip.x + chip_w * 0.5F, chip.y + u(5)}, 6, 6, theme::W);
        } else {
            text_mid(draw, Font::regular, 0.7F, chip.x + u(3), chip.y + u(5), theme::Z, chip_text);
        }
        if (hovered) {
            tooltip(tr("Click to bind"));
        }
    }
    ImGui::PushID(id.c_str());
    if (render_profile_actions(draw, {area.x - u(10), area.y + u(16)}, area_w + u(10), id)) {
        legit_profiles.shown.clear();
        ImGui::PopID();
        return;
    }
    ImGui::PopID();
    draw->PushClipRect({area.x, area.y + u(36)}, {area.x + area_w, end.y - u(6)}, true);
    render_profile_modules(draw, {area.x - u(6), area.y + u(36)}, area_w, id);
    draw->PopClipRect();
}

bool legit_matches(std::string_view name) {
    std::string query(legit_search);
    query.erase(0, query.find_first_not_of(' '));
    query.erase(query.find_last_not_of(' ') + 1);
    if (query.empty()) {
        return true;
    }
    const auto lower = [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    };
    std::string haystack(name);
    std::transform(haystack.begin(), haystack.end(), haystack.begin(), lower);
    std::transform(query.begin(), query.end(), query.begin(), lower);
    return haystack.find(query) != std::string::npos;
}

bool legit_searching() {
    for (const char c : legit_search) {
        if (c == '\0') {
            return false;
        }
        if (c != ' ') {
            return true;
        }
    }
    return false;
}

void select_card(Base& feature) {
    sidecar = sidecar == &feature ? nullptr : &feature;
}

void render_module_card(ImDrawList* draw, Base& feature, ImVec2 min, float width) {
    auto& view = view_of(feature);
    const float height = u(22);
    float& shift = card_shift[&feature];
    shift = approach(shift, sidecar == &feature ? 1.0F : 0.0F, 0.15F);
    min.x += u(2.0F * shift);
    const ImVec2 max(min.x + width - u(2.0F * shift), min.y + height);
    const float mid = min.y + height * 0.5F;
    const bool searching = legit_searching();

    const float settings_x = max.x - u(10);
    const ImVec2 settings_min(settings_x - u(6), mid - u(11));
    const float switch_x = settings_x - u(22.5F);
    const bool capturing = capturing_feature == &feature;
    const bool touch = touch_input();
    const bool on_screen = touch && touch_buttons::is_shown(feature);
    const std::string_view bound =
        touch ? std::string_view() : (capturing ? std::string_view("...") : key_name(feature.bind()));
    const float chip_w = bound.size() <= 1 ? u(10) : text_width(Font::regular, 0.8F, bound) + u(5);
    const ImVec2 chip_min(switch_x - chip_w - u(8), mid - u(5));
    const float star_x = min.x + u(10);

    bool right_clicked = false;
    const bool clicked = button("card", min, {max.x - min.x, height}, &right_clicked);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool configurable = !feature.settings().empty();
    const bool on_settings = configurable && mouse.x >= settings_min.x && mouse.x <= settings_min.x + u(16);
    const bool show_chip = touch || feature.bind() != 0 || capturing || (hovered && !on_settings);
    const bool on_chip = show_chip && mouse.x >= chip_min.x && mouse.x <= chip_min.x + chip_w;
    const bool on_star = searching && std::abs(mouse.x - (star_x + u(3))) <= u(5);

    if (right_clicked && configurable) {
        select_card(feature);
    } else if (clicked && on_star) {
        feature.set_favorite(!feature.is_favorite());
    } else if (clicked && on_settings) {
        select_card(feature);
    } else if (clicked && on_chip) {
        if (touch) {
            button_options = &feature;
            button_options_anim = touch_buttons::is_shown(feature) ? 1.0F : 0.0F;
        } else {
            capturing_feature = capturing ? nullptr : &feature;
        }
    } else if (clicked) {
        toggle(feature);
    }
    const bool enabled = feature.is_enabled();
    view.toggle_anim = approach(view.toggle_anim, enabled ? 1.0F : 0.0F, 0.15F);

    draw->AddRectFilled(min, max, theme::lerp(theme::m, theme::H, view.toggle_anim), u(3));
    if (hovered && !on_settings) {
        draw->AddRectFilled(min, max, theme::E, u(3));
    }
    draw->AddRectFilled(min, {min.x + u(2), max.y}, enabled ? theme::accent().start : theme::y, u(3),
                        ImDrawFlags_RoundCornersLeft);

    float name_x = min.x + u(10);
    if (searching) {
        image_centered(draw, "newstar", {star_x + u(3), mid}, 6, 6, feature.is_favorite() ? theme::I : theme::K);
        name_x += u(12);
    }
    text_mid(draw, Font::regular, 0.75F, name_x, mid, enabled ? theme::white : theme::A, feature.name());
    widgets::render_switch(draw, {switch_x, mid - u(3.5F)}, view.toggle_anim, hovered && !on_settings, theme::i);

    if (show_chip) {
        draw->AddRectFilled(chip_min, {chip_min.x + chip_w, chip_min.y + u(10)}, theme::rgb(255, 255, 255, 15),
                            u(1.5F));
        if (on_screen) {
            image_centered(draw, touch_buttons::icon_name(feature), {chip_min.x + chip_w * 0.5F, mid}, 7, 7,
                           theme::accent().start);
        } else if (bound.empty()) {
            image_centered(draw, "newbind", {chip_min.x + chip_w * 0.5F, mid}, 5, 5, theme::Z);
        } else {
            text_mid(draw, Font::regular, 0.8F, chip_min.x + (chip_w - text_width(Font::regular, 0.8F, bound)) * 0.5F,
                     mid, theme::Z, bound);
        }
    }
    if (hovered && on_settings) {
        draw->AddRectFilled(settings_min, {settings_min.x + u(16), settings_min.y + u(22)}, theme::E, u(2));
    }
    if (configurable) {
        image_centered(draw, "settingdots", {settings_x + u(3), mid}, 1.2F, 6,
                       hovered && on_settings ? theme::f : theme::W);
    }

    if (sidecar != nullptr && sidecar != &feature) {
        draw->AddRectFilled(min, max, theme::rgb(26, 25, 26, 204), u(3));
    }
}

float list_options_height(const setting::List& list, bool sidecar_style) {
    const float input = sidecar_style ? 4.0F + 16.0F + 5.0F : 20.0F;
    const float row = sidecar_style ? 20.0F : 17.5F;
    return input + row * static_cast<float>(list.entries().size()) + 2.0F;
}

void render_list_options(ImDrawList* draw, setting::List& list, ImVec2 min, float width, bool sidecar_style) {
    const ImU32 selected = list.blocked() ? kBlockColor : theme::accent().start;
    float y = min.y + (sidecar_style ? u(4) : 0.0F);
    const float input_h = sidecar_style ? u(16) : u(20);
    const ImVec2 field(min.x + u(5), y + (sidecar_style ? 0.0F : u(2)));
    const float field_w = width - u(10);
    const float field_h = sidecar_style ? input_h : u(16);
    draw->AddRect(field, {field.x + field_w, field.y + field_h},
                  ImGui::IsMouseHoveringRect(field, {field.x + field_w, field.y + field_h}) ? theme::y : theme::l, u(4),
                  0, u(0.75F));
    ImGui::PushFont(font(Font::regular), font_size(0.8F));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::Z);
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, theme::h);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {u(4), (field_h - font_size(0.8F)) * 0.5F});
    ImGui::SetCursorScreenPos(field);
    ImGui::SetNextItemWidth(field_w - u(14));
    const bool submitted = ImGui::InputTextWithHint("##add", std::string(tr("Add entry...")).c_str(), list_input.data(),
                                                    list_input.size(), ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(3);
    ImGui::PopFont();
    const ImVec2 action(field.x + field_w - u(12), field.y + (field_h - u(10)) * 0.5F);
    const bool added = button("add", action, {u(10), u(10)});
    image_centered(draw, "newadd", {action.x + u(5), action.y + u(5)}, 6, 6,
                   ImGui::IsItemHovered() ? theme::lerp(selected, theme::white, 0.25F) : selected);
    if ((submitted || added) && list_input[0] != '\0') {
        list.add(list_input.data());
        list_input[0] = '\0';
    }
    y += input_h + (sidecar_style ? u(5) : 0.0F);

    const float row_h = sidecar_style ? u(20) : u(17.5F);
    const float inset = u(5);
    const float indicator = sidecar_style ? u(4) : u(5);
    for (std::size_t index = 0; index < list.entries().size(); ++index) {
        const auto& entry = list.entries()[index];
        const ImVec2 row(min.x, y);
        ImGui::PushID(static_cast<int>(index));
        const ImVec2 remove_at(row.x + width - inset - u(5) - u(8), row.y);
        const bool remove_hovered = ImGui::IsMouseHoveringRect(remove_at, {remove_at.x + u(8), remove_at.y + row_h});
        const bool removed = button("remove", remove_at, {u(8), row_h});
        const bool toggled =
            !remove_hovered && button("entry", {row.x + inset, row.y}, {width - inset * 2.0F - u(13), row_h});
        const bool hovered = ImGui::IsMouseHoveringRect({row.x + inset, row.y}, {row.x + width - inset, row.y + row_h});
        ImGui::PopID();
        draw->AddRectFilled({row.x + inset, row.y + u(1)}, {row.x + width - inset, row.y + row_h - u(1)},
                            sidecar_style ? kListEntry : theme::m);
        if (hovered) {
            draw->AddRectFilled({row.x + inset + u(0.5F), row.y + u(1.5F)},
                                {row.x + width - inset - u(0.5F), row.y + row_h - u(1.5F)}, theme::i);
        }
        const float mid = row.y + row_h * 0.5F;
        const ImVec2 dot(row.x + inset + u(5), mid - indicator * 0.5F + (sidecar_style ? u(0.5F) : 0.0F));
        if (entry.enabled) {
            draw->AddRectFilled(dot, {dot.x + indicator, dot.y + indicator}, selected, u(0.5F));
        } else {
            draw->AddRect(dot, {dot.x + indicator, dot.y + indicator}, theme::W, u(0.5F), 0, u(1));
        }
        const ImU32 color = entry.enabled ? (hovered ? theme::A : theme::Z) : (hovered ? theme::Z : theme::h);
        draw->PushClipRect({row.x + inset + u(15), row.y}, {remove_at.x - u(2), row.y + row_h}, true);
        text_mid(draw, Font::regular, 0.9F, row.x + inset + u(15), mid, color, entry.name);
        draw->PopClipRect();
        image_centered(draw, "newclose", {remove_at.x + u(4), mid}, 10, 10, remove_hovered ? theme::A : theme::W);
        if (removed) {
            list.remove(index);
            break;
        }
        if (toggled) {
            list.toggle(index);
        }
        y += row_h;
    }
}

void render_list_popup() {
    if (list_editor == nullptr || list_editor_sidecar) {
        return;
    }
    const float width = u(kListEditorWidth);
    const float header = u(20);
    const float height = header + u(list_options_height(*list_editor, false)) + u(4);
    const ImVec2 min(list_editor_anchor.x + u(4), list_editor_anchor.y);
    ImGui::SetNextWindowPos(min);
    ImGui::SetNextWindowSize({width, height});
    ImGui::Begin("##list_editor", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings);
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 max(min.x + width, min.y + height);
    draw->AddRectFilled(min, max, theme::i, u(3));
    draw->AddRect(min, max, theme::l, u(3), 0, u(0.75F));
    const ImVec2 header_icon(min.x + u(7), min.y + header * 0.5F - u(3));
    image(draw, list_editor->blocked() ? "newblockedlist" : "newallowedlist", header_icon, 6, 6, theme::A);
    image(draw, list_editor->blocked() ? "newblocked" : "newallowed", header_icon, 6, 6,
          list_editor->blocked() ? kBlockColor : theme::accent().start);
    text_mid(draw, Font::regular, 0.9F, min.x + u(19), min.y + header * 0.5F, theme::A, list_editor->display_title());
    const ImVec2 close(max.x - u(15), min.y + u(3));
    const bool closed = button("close", close, {u(12), u(14)});
    image_centered(draw, "newclose", {close.x + u(6), min.y + header * 0.5F}, 11, 11,
                   ImGui::IsItemHovered() ? theme::A : theme::W);
    render_list_options(draw, *list_editor, {min.x, min.y + header}, width, false);
    ImGui::End();
    if (closed) {
        list_editor = nullptr;
    }
}

void render_filter_popup() {
    if (filter_editor == nullptr) {
        return;
    }
    const float width = u(kListEditorWidth);
    const float header = u(20);
    const float chips = u(18);
    const auto ignores = filter_editor->ignores();
    const float height = header + chips + u(widgets::toggle_height) * static_cast<float>(ignores.size()) + u(4);
    const ImVec2 min(filter_editor_anchor.x + u(4), filter_editor_anchor.y);
    ImGui::SetNextWindowPos(min);
    ImGui::SetNextWindowSize({width, height});
    ImGui::Begin("##filter_editor", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings);
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 max(min.x + width, min.y + height);
    draw->AddRectFilled(min, max, theme::i, u(3));
    draw->AddRect(min, max, theme::l, u(3), 0, u(0.75F));
    text_mid(draw, Font::regular, 0.9F, min.x + u(7), min.y + header * 0.5F, theme::A, tr("Target Settings"));
    const ImVec2 close(max.x - u(15), min.y + u(3));
    const bool closed = button("close", close, {u(12), u(14)});
    image_centered(draw, "newclose", {close.x + u(6), min.y + header * 0.5F}, 11, 11,
                   ImGui::IsItemHovered() ? theme::A : theme::W);

    const auto kinds = filter_editor->kinds();
    const float gap = u(2);
    const float chip_w =
        (width - u(10) - gap * static_cast<float>(kinds.size() - 1)) / static_cast<float>(kinds.size());
    for (std::size_t index = 0; index < kinds.size(); ++index) {
        setting::Boolean& kind = *kinds[index];
        const ImVec2 chip(min.x + u(5) + (chip_w + gap) * static_cast<float>(index), min.y + header);
        ImGui::PushID(static_cast<int>(index));
        const bool pressed = button("kind", chip, {chip_w, chips - u(4)});
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        const ImVec2 chip_max(chip.x + chip_w, chip.y + chips - u(4));
        draw->AddRectFilled(chip, chip_max, kind.value() ? theme::accent().start : (hovered ? theme::W : theme::l),
                            u(2));
        draw->AddRectFilled({chip.x + u(0.5F), chip.y + u(0.5F)}, {chip_max.x - u(0.5F), chip_max.y - u(0.5F)},
                            kind.value() ? theme::lerp(theme::accent().start, theme::i, 0.6F) : theme::i, u(2));
        const std::string_view label = tr(kind.name());
        text_mid(draw, Font::regular, 0.6F, chip.x + (chip_w - text_width(Font::regular, 0.6F, label)) * 0.5F,
                 (chip.y + chip_max.y) * 0.5F, kind.value() || hovered ? theme::A : theme::Z, label);
        describe_on_hover(kind, chip, chip_max);
        if (pressed) {
            kind.set_value(!kind.value());
        }
    }

    rendering_filter_editor = true;
    float y = min.y + header + chips;
    for (std::size_t index = 0; index < ignores.size(); ++index) {
        render_setting(draw, *ignores[index], {min.x, y}, width, theme::i, 100 + static_cast<int>(index));
        describe_on_hover(*ignores[index], {min.x, y}, {max.x, y + u(widgets::toggle_height)});
        y += u(widgets::toggle_height);
    }
    rendering_filter_editor = false;
    ImGui::End();
    if (closed) {
        filter_editor = nullptr;
    }
}

void render_button_options() {
    if (button_options == nullptr) {
        return;
    }
    constexpr float kWidth = 150.0F;
    constexpr float kHeader = 22.0F;
    const float height = kHeader + widgets::toggle_height + widgets::mode_height + 4.0F;
    const ImVec2 size(u(kWidth), u(height));
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 min((io.DisplaySize.x - size.x) * 0.5F, (io.DisplaySize.y - size.y) * 0.5F);
    ImGui::SetNextWindowPos(min);
    ImGui::SetNextWindowSize(size);
    ImGui::Begin("##button_options", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings);
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 max(min.x + size.x, min.y + size.y);
    draw->AddRectFilled(min, max, theme::i, u(4));
    draw->AddRect(min, max, theme::l, u(4), 0, u(0.75F));
    const float title_mid = min.y + u(kHeader * 0.5F + 1);
    image_centered(draw, touch_buttons::icon_name(*button_options), {min.x + u(11), title_mid}, 9, 9,
                   theme::accent().start);
    text_mid(draw, Font::bold, 0.85F, min.x + u(19), title_mid, theme::A, button_options->name());
    const ImVec2 close(max.x - u(18), min.y + u(3));
    const bool closed = button("close", close, {u(14), u(16)});
    image_centered(draw, "newclose", {close.x + u(7), title_mid}, 11, 11, ImGui::IsItemHovered() ? theme::A : theme::W);

    float y = min.y + u(kHeader);
    bool shown = touch_buttons::is_shown(*button_options);
    if (widgets::toggle(draw, tr("Show on screen"), shown, button_options_anim, {min.x, y}, size.x, theme::i)) {
        touch_buttons::set_shown(*button_options, shown);
    }
    describe_row(19, "Puts a button on screen that toggles this module", {min.x, y}, size.x, widgets::toggle_height);
    y += u(widgets::toggle_height);
    static constexpr std::string_view kStyles[]{"Icon", "Name"};
    int style = touch_buttons::shows_name(*button_options) ? 1 : 0;
    ImGui::PushID("style");
    if (widgets::mode(draw, tr("Display"), kStyles, style, {min.x, y}, size.x, theme::i)) {
        touch_buttons::set_shows_name(*button_options, style == 1);
    }
    ImGui::PopID();
    describe_row(20, "Icon: shows the module's icon on the button\nName: shows the module's name", {min.x, y}, size.x,
                 widgets::mode_height);
    ImGui::End();
    if (closed) {
        button_options = nullptr;
    }
}

void render_sidecar(ImVec2 frame_min, ImVec2 frame_max) {
    sidecar_anim = approach(sidecar_anim, sidecar != nullptr ? 1.0F : 0.0F, 0.15F);
    if (sidecar != nullptr) {
        if (sidecar_shown != sidecar) {
            sidecar_scroll = 0.0F;
        }
        sidecar_shown = sidecar;
    }
    if (sidecar_anim <= 0.0F || sidecar_shown == nullptr) {
        return;
    }
    Base& shown = *sidecar_shown;

    const float width = u(120);
    const float eased = 1.0F - (1.0F - sidecar_anim) * (1.0F - sidecar_anim);
    const ImVec2 min(frame_max.x - width * eased, frame_min.y + u(40));
    const ImVec2 max(min.x + width, frame_max.y);
    ImGui::SetCursorScreenPos(min);
    ImGui::BeginChild("sidecar", {width, max.y - min.y}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                          ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, max, theme::m, u(2), ImDrawFlags_RoundCornersBottomRight);
    draw->AddRectFilled(min, {min.x + u(0.5F), max.y}, theme::k);

    const float mid = min.y + u(10);
    if (button("sidecar_back", min, {u(15), u(20)})) {
        sidecar = nullptr;
    }
    image_centered(draw, "moduleback", {min.x + u(8.5F), mid}, 5, 5, ImGui::IsItemHovered() ? theme::f : theme::W);

    const ImVec2 pill_min(max.x - u(4) - u(14), mid - u(5));
    draw->AddRectFilled(pill_min, {pill_min.x + u(14), pill_min.y + u(10)}, theme::rgb(46, 45, 47), u(2));
    const std::string_view state = tr(shown.is_enabled() ? "ON" : "OFF");
    text_mid(draw, Font::regular, 0.6F, pill_min.x + (u(14) - text_width(Font::regular, 0.6F, state)) * 0.5F, mid,
             theme::A, state);

    const ImVec2 star_min(pill_min.x - u(12), mid - u(3.5F));
    if (button("sidecar_star", star_min, {u(10), u(7)})) {
        shown.set_favorite(!shown.is_favorite());
    }
    image_centered(draw, "newstar", {star_min.x + u(5), mid}, 6, 6, shown.is_favorite() ? theme::I : theme::W);

    draw->PushClipRect({min.x + u(17), min.y}, {star_min.x - u(2), min.y + u(20)}, true);
    text_mid(draw, Font::bold, 0.75F, min.x + u(17), mid, theme::white, shown.name());
    draw->PopClipRect();

    ImVec2 body(min.x, min.y + u(20));
    if (shown.id() == "overlay.replay") {
        const ImVec2 at{body.x + u(5), body.y + u(3)};
        const ImVec2 size{width - u(10), u(15)};
        const bool open = button("open_replay_editor", at, size);
        draw->AddRectFilled(at, {at.x + size.x, at.y + size.y}, ImGui::IsItemHovered() ? theme::R : theme::r, u(3));
        text_mid(draw, Font::regular, 0.75F, at.x + u(7), at.y + size.y * 0.5F, theme::A, "Open Replay Studio");
        if (open)
            replay::editor::open();
        body.y += u(21);
    }
    rendering_sidecar = true;
    const bool editing = list_editor != nullptr && list_editor_sidecar && sidecar == &shown;
    if (editing) {
        const ImVec2 header(body.x, body.y);
        if (button("list_back", header, {width, u(16)})) {
            list_editor = nullptr;
        }
        const bool back_hovered = ImGui::IsItemHovered();
        if (list_editor != nullptr) {
            const float header_mid = header.y + u(8);
            image_centered(draw, "moduleback", {header.x + u(8.5F), header_mid}, 5, 5,
                           back_hovered ? theme::f : theme::W);
            image_centered(draw, list_editor->blocked() ? "newblocked" : "newallowed", {header.x + u(19), header_mid},
                           6, 6, list_editor->blocked() ? kBlockColor : theme::accent().start);
            text_mid(draw, Font::regular, 0.85F, header.x + u(26), header_mid, theme::A, list_editor->display_title());
            render_list_options(draw, *list_editor, {body.x, body.y + u(16)}, width, true);
        }
    } else if (settings_height(shown) <= 0.0F) {
        text(draw, Font::regular, 0.75F, {body.x + u(4), body.y + u(4)}, theme::h, tr("No settings"));
    } else {
        const float content = u(settings_height(shown));
        const float visible = max.y - body.y;
        if (ImGui::IsMouseHoveringRect(body, max) && ImGui::GetIO().MouseWheel != 0.0F) {
            sidecar_scroll -= ImGui::GetIO().MouseWheel * u(8);
        }
        widgets::touch_scroll(body, max, sidecar_scroll);
        sidecar_scroll = std::clamp(sidecar_scroll, 0.0F, std::max(0.0F, content - visible));
        draw->PushClipRect(body, max, true);
        render_settings(draw, shown, {body.x, body.y - sidecar_scroll}, width, theme::m, 100);
        draw->PopClipRect();
    }
    rendering_sidecar = false;
    ImGui::EndChild();
}

void render_legit_entry(ImDrawList* draw, ImVec2 row, float row_w, int index, std::string_view icon,
                        std::string_view label, int count, bool favorites) {
    ImGui::PushID(index);
    if (button("entry", row, {row_w, u(18)}) && legit_selected != index) {
        legit_selected = index;
        legit_search[0] = '\0';
        sidecar = nullptr;
    }
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    const bool selected = legit_selected == index;
    float& hover = legit_row_hover[static_cast<std::size_t>(index)];
    hover = approach(hover, hovered && !selected ? 1.0F : 0.0F, 0.15F);
    if (selected) {
        draw->AddRectFilled(row, {row.x + row_w, row.y + u(18)}, theme::rgb(34, 33, 34), u(3));
    } else if (hover > 0.0F) {
        draw->AddRectFilled(row, {row.x + row_w, row.y + u(18)},
                            theme::rgb(255, 255, 255, static_cast<int>(5.0F * hover)), u(3));
    }

    ImU32 tint = selected ? theme::white : (hovered ? theme::f : theme::rgb(115, 113, 115));
    if (favorites) {
        tint = hovered && !selected ? theme::rgb(255, 160, 84) : theme::I;
    }
    const float mid = row.y + u(9);
    image(draw, icon, {row.x + u(6), mid - u(3)}, 6, 6, tint);
    text_mid(draw, Font::regular, 0.75F, row.x + u(18), mid, tint, label);
    draw->AddRectFilled({row.x + row_w - u(7), mid - u(1.5F)}, {row.x + row_w - u(6), mid + u(1.5F)},
                        theme::rgb(0, 0, 0, 0));
    image(draw, "expandarrow", {row.x + row_w - u(8), mid - u(1.5F)}, 1.5F, 3, theme::W);

    if (count > 0) {
        const std::string number = std::to_string(count);
        const ImVec2 badge(row.x + row_w - u(14) - u(12), mid - u(4));
        draw->AddRectFilled(badge, {badge.x + u(12), badge.y + u(8)}, theme::rgb(255, 255, 255, 7), u(2));
        text_mid(draw, Font::regular, 0.65F, badge.x + (u(12) - text_width(Font::regular, 0.65F, number)) * 0.5F, mid,
                 selected ? theme::white : theme::h, number);
    }
}

int hud_group = 1;
char hud_search[64] = {};

std::string_view hud_icon(const Base& feature) {
    static const std::unordered_map<std::string_view, std::string_view> icons{
        {"overlay.fps", "fps"},
        {"overlay.clock", "clock_mod"},
        {"overlay.coords", "coords"},
        {"overlay.potion_status", "potion_status"},
        {"overlay.reach_display", "reach_display"},
        {"overlay.keystrokes", "keystrokes"},
        {"overlay.compass", "compass_active"},
        {"overlay.armor_status", "armor_status"},
        {"overlay.cooldown", "cooldowns"},
        {"overlay.scoreboard", "scoreboard"},
        {"game.clear_water", "clearwater"},
        {"game.no_hurt_cam", "legit_mode_icon"},
        {"game.no_jump_delay", "no_jump_delay"},
        {"game.time_changer", "time_changer"},
        {"game.weather", "weather"}};
    const auto found = icons.find(feature.id());
    return found == icons.end() ? std::string_view("legit_mode_icon") : found->second;
}

bool hud_listed(const Base& feature) {
    if (!client::feature::is_hud_module(feature.category())) {
        return false;
    }
    if ((hud_group == 0 && !feature.is_favorite()) || (hud_group == 2 && feature.category() != Category::hud) ||
        (hud_group == 3 && feature.category() != Category::game)) {
        return false;
    }
    std::string query(hud_search);
    std::string name(feature.name());
    std::transform(query.begin(), query.end(), query.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return query.empty() || name.find(query) != std::string::npos;
}

void render_hud_card(ImDrawList* draw, Base& feature, ImVec2 min, ImVec2 size) {
    auto& view = view_of(feature);
    const ImVec2 max(min.x + size.x, min.y + size.y);
    bool right_clicked = false;
    const bool clicked = button("hud_card", min, size, &right_clicked);
    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 dots(max.x - u(15), min.y + u(5.5F));
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool on_dots =
        mouse.x >= dots.x - u(3) && mouse.x <= dots.x + u(9) && mouse.y >= min.y && mouse.y <= min.y + u(20);
    if (right_clicked || (clicked && on_dots)) {
        select_card(feature);
    } else if (clicked) {
        toggle(feature);
    }
    const bool enabled = feature.is_enabled();
    view.toggle_anim = approach(view.toggle_anim, enabled ? 1.0F : 0.0F, 0.15F);
    draw->AddRectFilled(min, max, hovered || enabled ? theme::R : theme::m, u(3));
    const int icon_start = draw->VtxBuffer.Size;
    image_centered(draw, hud_icon(feature), {min.x + u(13), min.y + u(14)}, 8.0F * 0.9F, 8.0F * 0.9F,
                   enabled ? theme::accent().start : (hovered ? theme::f : theme::W));
    if (enabled) {
        theme::shade_accent(draw, icon_start, min.x + u(9), min.x + u(17));
    }
    widgets::render_switch(draw, {max.x - u(40), min.y + u(10.5F)}, view.toggle_anim, hovered && !on_dots, theme::i);
    image_centered(draw, "settingdots", {dots.x + u(3), min.y + u(14)}, 1.2F, 6,
                   hovered && on_dots ? theme::f : theme::W);
    text_mid(draw, Font::regular, 0.9F, min.x + u(10), max.y - u(15), enabled ? theme::white : theme::Z,
             feature.name());
    if (sidecar != nullptr && sidecar != &feature) {
        draw->AddRectFilled(min, max, theme::rgb(26, 25, 26, 204), u(3));
    }
}

void render_hud_tab(ImDrawList* draw, ImVec2 origin, ImVec2 end) {
    constexpr std::string_view groups[] = {"Favorite", "All", "HUD", "Game"};
    float x = origin.x + u(12.5F);
    const float bar_y = origin.y + u(46);
    for (int group = 0; group < 4; ++group) {
        const std::string_view label = tr(groups[group]);
        const float width = text_width(Font::regular, 0.75F, label);
        ImGui::PushID(group);
        if (button("hud_group", {x, bar_y}, {width, u(12)})) {
            hud_group = group;
        }
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        const bool selected = hud_group == group;
        text(draw, Font::regular, 0.75F, {x, bar_y}, selected ? theme::white : (hovered ? theme::Z : theme::W), label);
        if (selected) {
            const int start = draw->VtxBuffer.Size;
            for (float dot = x; dot < x + width + u(1); dot += u(2)) {
                draw->AddRectFilled({dot, bar_y + u(10)}, {dot + u(1), bar_y + u(11)}, theme::accent().start);
            }
            theme::shade_accent(draw, start, x, x + width);
        }
        x += width + u(17.5F);
    }

    const float search_w = u(110);
    const ImVec2 search(end.x - u(10) - search_w, origin.y + u(43));
    if (const ImVec2 studio{search.x - u(79), search.y}; studio.x >= x + u(2)) {
        const auto maximum = ImVec2{studio.x + u(72), studio.y + u(16)};
        const bool open = button("replay_studio", studio, {u(72), u(16)});
        const auto tint = ImGui::IsItemHovered() ? theme::R : theme::r;
        draw->AddRectFilled(studio, maximum, tint, u(4));
        text_mid(draw, Font::regular, 0.75F, studio.x + u(9), studio.y + u(8), theme::A, "Replay Studio");
        if (open)
            replay::editor::open();
    }
    draw->AddRectFilled(search, {search.x + search_w, search.y + u(16)}, theme::r, u(4));
    draw->AddRect(search, {search.x + search_w, search.y + u(16)}, theme::s, u(4), 0, u(0.75F));
    image_centered(draw, "newsearch", {search.x + u(8), search.y + u(8)}, 6, 6, theme::W);
    ImGui::PushFont(font(Font::regular), font_size(0.75F));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::A);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0F, (u(16) - font_size(0.75F)) * 0.5F});
    ImGui::SetCursorScreenPos({search.x + u(15), search.y});
    ImGui::SetNextItemWidth(search_w - u(20));
    ImGui::InputTextWithHint("##hud_search", std::string(tr("Search...")).c_str(), hud_search, sizeof(hud_search));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    ImGui::PopFont();

    std::vector<Base*> listed;
    for (const auto& feature : client::feature::Manager::instance().features()) {
        if (hud_listed(*feature)) {
            listed.push_back(feature.get());
        }
    }
    const ImVec2 grid(origin.x + u(6), origin.y + u(64));
    const float grid_w = end.x - u(6) - grid.x;
    if (listed.empty()) {
        const std::string_view empty = tr(hud_group == 0 ? "No Favorites" : "No modules");
        image_centered(draw, "empty", {(grid.x + end.x) * 0.5F, (grid.y + end.y) * 0.5F - u(8)}, 20, 20, theme::A);
        text_mid(draw, Font::regular, 0.85F, (grid.x + end.x - text_width(Font::regular, 0.85F, empty)) * 0.5F,
                 (grid.y + end.y) * 0.5F + u(12), theme::h, empty);
        return;
    }
    ImGui::SetCursorScreenPos(grid);
    ImGui::BeginChild("hud_cards", {grid_w, end.y - u(6) - grid.y}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    ImDrawList* cards = ImGui::GetWindowDrawList();
    const ImVec2 base = ImGui::GetCursorScreenPos();
    const float card_w = grid_w / 4.0F;
    const float card_h = u(50);
    for (std::size_t index = 0; index < listed.size(); ++index) {
        const float column = static_cast<float>(index % 4);
        const float row = static_cast<float>(index / 4);
        ImGui::PushID(listed[index]);
        render_hud_card(cards, *listed[index], {base.x + column * card_w + u(1), base.y + row * (card_h + u(3))},
                        {card_w - u(3), card_h});
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos({base.x, base.y + std::ceil(static_cast<float>(listed.size()) / 4.0F) * (card_h + u(3))});
    ImGui::Dummy({0.0F, 0.0F});
    ImGui::EndChild();
}

bool legit_listed(const Base& feature) {
    return feature.category() != Category::overlay && !client::feature::is_hud_module(feature.category()) &&
        feature.available() && !feature.broken() && feature.id() != "visual.instant_inventory";
}

void render_legit() {
    const ImVec2 size(u(400), u(240));
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos({io.DisplaySize.x * 0.5F, io.DisplaySize.y * 0.5F}, ImGuiCond_Once, {0.5F, 0.5F});
    ImGui::SetNextWindowSize(size);
    ImGui::Begin("##standalone", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoSavedSettings);
    // the window can be dragged, and its size follows the gui scale, so it's kept fully on screen every frame
    const ImVec2 placed = ImGui::GetWindowPos();
    const ImVec2 kept(std::clamp(placed.x, 0.0F, std::max(0.0F, io.DisplaySize.x - size.x)),
                      std::clamp(placed.y, 0.0F, std::max(0.0F, io.DisplaySize.y - size.y)));
    if (kept.x != placed.x || kept.y != placed.y) {
        ImGui::SetWindowPos(kept);
    }
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetWindowPos();
    const ImVec2 end(origin.x + size.x, origin.y + size.y);
    frame_body(draw, origin, end, theme::i, 2);

    draw->AddRectFilled(origin, {end.x, origin.y + u(40)}, theme::r, u(2), ImDrawFlags_RoundCornersTop);
    draw->AddRectFilled({origin.x, origin.y + u(39)}, {end.x, origin.y + u(39.5F)}, theme::s);
    const ImVec2 logo_size = logo(draw, at(origin, 6, 6), 8.0F);
    if (button("blatant", at(origin, 6, 6), logo_size)) {
        style = Style::blatant;
    }
    if (ImGui::IsItemHovered()) {
        tooltip(tr("Blatant gui"));
    }

    static std::array<float, 2> glyph_hover{};
    constexpr std::string_view glyphs[] = {"newsettings", "newoverlays_2x"};
    for (int glyph = 0; glyph < 2; ++glyph) {
        const ImVec2 box(end.x - u(15 + 15 * static_cast<float>(glyph)), origin.y + u(5));
        ImGui::PushID(glyph);
        if (button("glyph", box, {u(10), u(10)})) {
            style = Style::blatant;
            if (glyph == 0) {
                main_settings_open = true;
            } else {
                overlays_open = true;
            }
        }
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        float& hover = glyph_hover[static_cast<std::size_t>(glyph)];
        hover = approach(hover, hovered ? 1.0F : 0.0F, 0.15F);
        if (hover > 0.0F) {
            draw->AddRectFilled(box, {box.x + u(10), box.y + u(10)},
                                theme::rgb(255, 255, 255, static_cast<int>(15.0F * hover)), u(5));
        }
        image_centered(draw, glyphs[glyph], {box.x + u(5), box.y + u(5)}, 6, 6, hovered ? theme::f : theme::V);
    }

    constexpr std::string_view tabs[] = {"Modules", "Friends", "Profiles", "HUD"};
    float tab_x = origin.x + u(6);
    for (int tab = 0; tab < 4; ++tab) {
        const std::string_view label = tr(tabs[tab]);
        const float label_w = text_width(Font::bold, 0.75F, label);
        const ImVec2 tab_min(tab_x, origin.y + u(18));
        ImGui::PushID(tab);
        if (button("tab", tab_min, {label_w + u(3), u(20)})) {
            legit_tab = tab;
        }
        const bool hovered = ImGui::IsItemHovered();
        ImGui::PopID();
        const bool selected = legit_tab == tab;
        text_mid(draw, Font::bold, 0.75F, tab_x + u(1.5F), tab_min.y + u(10),
                 selected ? theme::A : (hovered ? theme::Z : theme::h), label);
        if (selected) {
            const int start = draw->VtxBuffer.Size;
            draw->AddRectFilled({tab_x + u(1.5F), tab_min.y + u(20.5F)},
                                {tab_x + u(1.5F) + label_w, tab_min.y + u(21.5F)}, theme::accent().start);
            theme::shade_accent(draw, start, tab_x, tab_x + label_w);
        }
        tab_x += label_w + u(15);
    }

    if (legit_tab == 3) {
        render_hud_tab(draw, origin, end);
        render_sidecar(origin, end);
        ImGui::End();
        return;
    }
    const ImVec2 side(origin.x, origin.y + u(40));
    text(draw, Font::bold, 1.0F, {side.x + u(10), side.y + u(7)}, theme::A, tr(tabs[legit_tab]));
    if (legit_tab == 1) {
        sidecar = nullptr;
        draw->AddRectFilled({origin.x + u(104), origin.y + u(40)}, {origin.x + u(104.5F), end.y}, theme::k);
        const ImVec2 list_min(origin.x + u(110), origin.y + u(46));
        const float list_w = std::min(u(200), end.x - list_min.x - u(6));
        float y = list_min.y + render_friend_rows(draw, list_min, list_w);
        draw->AddRectFilled({list_min.x, y + u(1.75F)}, {list_min.x + list_w, y + u(2.25F)}, theme::m);
        render_friend_settings(draw, {list_min.x, y + u(4)}, list_w);
        ImGui::End();
        return;
    }
    if (legit_tab == 2) {
        sidecar = nullptr;
        render_legit_profiles(draw, origin, end);
        ImGui::End();
        return;
    }

    float y = side.y + u(7) + font_size(1.0F) + u(5);
    const float row_w = u(104 - 12);
    int favorites_count = 0;
    for (const auto& feature : client::feature::Manager::instance().features()) {
        favorites_count += feature->is_favorite() && legit_listed(*feature) ? 1 : 0;
    }
    render_legit_entry(draw, {side.x + u(6), y}, row_w, 0, "newfavorites", tr("Favorites"), favorites_count, true);
    y += u(18 + 3);
    for (int index = 0; index < static_cast<int>(category_views.size()); ++index) {
        const auto& category = category_views[static_cast<std::size_t>(index)];
        int enabled = 0;
        for (const auto& feature : client::feature::Manager::instance().features()) {
            enabled += feature->category() == category.category && feature->is_enabled() && legit_listed(*feature)
                ? 1 : 0;
        }
        render_legit_entry(draw, {side.x + u(6), y}, row_w, index + 1, category.icon, category_label(category.category),
                           enabled, false);
        y += u(18 + 2);
    }
    draw->AddRectFilled({origin.x + u(104), origin.y + u(40)}, {origin.x + u(104.5F), end.y}, theme::k);

    const ImVec2 area(origin.x + u(114), origin.y + u(47));
    const float area_w = end.x - u(10) - area.x;
    draw->AddRectFilled(area, {area.x + area_w, area.y + u(16)}, theme::r, u(4));
    draw->AddRect(area, {area.x + area_w, area.y + u(16)}, theme::s, u(4), 0, u(0.75F));
    image_centered(draw, "newsearch", {area.x + u(8), area.y + u(8)}, 6, 6, theme::W);
    ImGui::PushFont(font(Font::regular), font_size(0.75F));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::A);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0.0F, (u(16) - font_size(0.75F)) * 0.5F});
    ImGui::SetCursorScreenPos({area.x + u(15), area.y});
    ImGui::SetNextItemWidth(area_w - u(20));
    ImGui::InputTextWithHint("##search", std::string(tr("Search modules...")).c_str(), legit_search,
                             sizeof(legit_search));
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
    ImGui::PopFont();

    std::vector<Base*> listed;
    const bool searching = legit_searching();
    for (const auto& feature : client::feature::Manager::instance().features()) {
        if (!legit_listed(*feature)) {
            continue;
        }
        if (searching) {
            if (legit_matches(feature->name())) {
                listed.push_back(feature.get());
            }
        } else if (legit_selected == 0
                       ? feature->is_favorite()
                       : feature->category() == category_views[static_cast<std::size_t>(legit_selected - 1)].category) {
            listed.push_back(feature.get());
        }
    }
    if (searching) {
        std::stable_sort(listed.begin(), listed.end(), [](const Base* a, const Base* b) {
            return a->is_favorite() && !b->is_favorite();
        });
    }

    const ImVec2 list(area.x, area.y + u(22));
    ImGui::SetCursorScreenPos(list);
    ImGui::BeginChild("cards", {area_w, end.y - u(6) - list.y}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    ImDrawList* cards = ImGui::GetWindowDrawList();
    const ImVec2 base = ImGui::GetCursorScreenPos();
    float bottom = base.y;
    for (std::size_t index = 0; index < listed.size(); ++index) {
        const ImVec2 min(base.x, base.y + static_cast<float>(index) * u(25));
        ImGui::PushID(listed[index]);
        render_module_card(cards, *listed[index], min, area_w);
        ImGui::PopID();
        bottom = min.y + u(25);
    }
    ImGui::SetCursorScreenPos({base.x, bottom});
    ImGui::Dummy({0.0F, 0.0F});
    ImGui::EndChild();

    render_sidecar(origin, end);
    ImGui::End();
}
}

ImVec4 overlay_frame_rect(const Base& feature) {
    auto& frame = overlay_frame(feature);
    if (frame.position.x == 0.0F && frame.position.y == 0.0F) {
        return {0.0F, 0.0F, 0.0F, 0.0F};
    }
    const bool shown = frame.rendered_frame >= ImGui::GetFrameCount() - 1;
    // frames live in the menu's units, which on touch are bigger than the hud's, so hand out pixels
    const float scale = canvas::unit_for(true);
    return {frame.position.x * scale, frame.position.y * scale, kFrameWidth * scale,
            shown ? frame.height * scale : 0.0F};
}

void load_frames() {
    load_frame("main", main_frame_position, main_collapsed);
    for (auto* frame : all_category_frames()) {
        load_frame(category_id(*frame), frame->position, frame->collapsed);
        frame->visible = platform::config::get_bool(frame_key(category_id(*frame), "visible"), frame->visible);
        frame->saved_visible = frame->visible;
    }
    load_frame("friends", friends_view.position, friends_view.collapsed);
    friends_open = platform::config::get_bool(frame_key("friends", "visible"), false);
    friends_saved_open = friends_open;
    load_frame("macros", macros_view.position, macros_view.collapsed);
    macros_open = platform::config::get_bool(frame_key("macros", "visible"), false);
    macros_saved_open = macros_open;
    load_frame("profiles", profiles_view.position, profiles_view.collapsed);
    profiles_open = platform::config::get_bool(frame_key("profiles", "visible"), false);
    profiles_saved_open = profiles_open;
}

void init() {
    ImGui::GetStyle().WindowShadowSize = 0.0F;
    ImFontAtlas* atlas = ImGui::GetIO().Fonts;
    canvas::load_fonts(atlas);
    icons::load(atlas);
    preferences::load();
    client::friends::load();
    language::load();
    accent_state.set(preferences::get().accent);
    gradient_state.set(preferences::get().gradient_end);
    category_views.front().visible = true;
    client::macros::load();
    load_frames();
    profiles_generation = client::profiles::generation();
    const std::string hint = touch_input() ? std::string(tr("Tap the BigTittes button to open the menu"))
                                           : std::string(tr("Injected, press")) + " " +
            ImGui::GetKeyName(preferences::get().bind) + " " + std::string(tr("to open the menu"));
    notification::push(notification::Kind::info, "BigTittes", hint, 5.0F);
}

void render() {
    if (replay::editor::is_open()) {
        replay::editor::draw();
        return;
    }
    canvas::fit_to_display(true);
    theme::sync();
    // a profile load only moves frames when their positions follow the profile
    if (profiles_generation != client::profiles::generation()) {
        profiles_generation = client::profiles::generation();
        if (client::profiles::frames_per_profile()) {
            load_frames();
            hud::forget_positions();
            touch_buttons::forget();
        }
    }

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0F);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, {1.0F, 1.0F});
    if (style == Style::blatant) {
        render_blatant();
    } else {
        render_legit();
    }
    render_list_popup();
    render_filter_popup();
    hotbar_editor::render_picker();
    render_button_options();
    render_binds();
    ImGui::PopStyleVar(3);
}

void toggle_module(client::feature::Base& feature) {
    toggle(feature);
}

std::optional<ImGuiKey> pressed_key() {
    for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart; ++key) {
        const auto candidate = static_cast<ImGuiKey>(key);
        if (candidate != ImGuiKey_Tab && ImGui::IsKeyPressed(candidate, false)) {
            return candidate;
        }
    }
    // mouse keys sit past the gamepad range; left and right stay free since they click the bind chip itself
    for (const ImGuiKey mouse : {ImGuiKey_MouseMiddle, ImGuiKey_MouseX1, ImGuiKey_MouseX2}) {
        if (ImGui::IsKeyPressed(mouse, false)) {
            return mouse;
        }
    }
    return std::nullopt;
}

void tick() {
    const ImGuiIO& io = ImGui::GetIO();
    if (is_menu_visible() && replay::editor::is_open()) {
        if (!io.WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) &&
            ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            replay::editor::close();
        }
        return;
    }
    if (capturing_bind) {
        if (const auto key = pressed_key()) {
            if (*key != ImGuiKey_Escape) {
                preferences::set_bind(*key);
            }
            capturing_bind = false;
        }
        return;
    }
    if (macros_view.stage == MacroStage::binding) {
        if (const auto key = pressed_key()) {
            macros_view.draft.bind = *key == ImGuiKey_Escape || *key == ImGuiKey_Delete || *key == ImGuiKey_Backspace
                ? 0
                : static_cast<int>(*key);
            macros_view.stage = MacroStage::adding;
        }
        return;
    }
    if (capturing_friend_bind) {
        if (const auto key = pressed_key()) {
            if (*key == ImGuiKey_Delete || *key == ImGuiKey_Backspace) {
                client::friends::set_bind(0);
            } else if (*key != ImGuiKey_Escape) {
                client::friends::set_bind(static_cast<int>(*key));
            }
            capturing_friend_bind = false;
        }
        return;
    }
    if (!profiles_view.capturing.empty()) {
        if (const auto key = pressed_key()) {
            const std::string id = profiles_view.capturing;
            profiles_view.capturing.clear();
            if (*key == ImGuiKey_Delete || *key == ImGuiKey_Backspace) {
                client::profiles::set_bind(id, 0);
                set_profile_status(id, tr("BIND REMOVED"), true);
            } else if (*key != ImGuiKey_Escape) {
                client::profiles::set_bind(id, static_cast<int>(*key));
                set_profile_status(id, tr("BOUND TO"), true);
            } else {
                set_profile_status(id, {}, false);
            }
        }
        return;
    }
    if (capturing_feature != nullptr) {
        if (const auto key = pressed_key()) {
            if (*key == ImGuiKey_Delete || *key == ImGuiKey_Backspace) {
                capturing_feature->set_bind(0);
            } else if (*key != ImGuiKey_Escape) {
                capturing_feature->set_bind(static_cast<int>(*key));
            }
            capturing_feature = nullptr;
        }
        return;
    }

    // closing the menu drops a profile that never got a name
    if (!is_menu_visible() && client::profiles::drafting()) {
        close_profile_popup();
    }
    if (io.WantTextInput) {
        return;
    }
    if (ImGui::IsKeyPressed(preferences::get().bind, false)) {
        set_menu_visible(!is_menu_visible());
    } else if (is_menu_visible() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        set_menu_visible(false);
    }
    for (const auto& feature : client::feature::Manager::instance().features()) {
        const int bind = feature->bind();
        if (bind == 0 || bind == preferences::get().bind) {
            continue;
        }
        const auto key = static_cast<ImGuiKey>(bind);
        if (feature->bind_activates()) {
            if (ImGui::IsKeyPressed(key, false)) {
                feature->bind_input(true);
            } else if (ImGui::IsKeyReleased(key)) {
                feature->bind_input(false);
            }
        } else if (ImGui::IsKeyPressed(key, false)) {
            toggle(*feature);
        }
    }
    for (const auto& entry : client::profiles::list()) {
        if (entry.bind != 0 && entry.bind != preferences::get().bind && !client::profiles::drafting() &&
            ImGui::IsKeyPressed(static_cast<ImGuiKey>(entry.bind), false)) {
            client::profiles::select(entry.id);
            break;
        }
    }
    const int friend_bind = client::friends::settings().bind;
    if (friend_bind != 0 && !is_menu_visible() && ImGui::IsKeyPressed(static_cast<ImGuiKey>(friend_bind), false)) {
        client::friends::request_crosshair_toggle();
    }
    // keys fire when released and mouse buttons when pressed, both only while playing
    if (!is_menu_visible()) {
        for (const auto& macro : client::macros::list()) {
            const auto key = static_cast<ImGuiKey>(macro.bind);
            const bool mouse = key >= ImGuiKey_MouseLeft && key <= ImGuiKey_MouseWheelY;
            if (macro.bind != 0 && (mouse ? ImGui::IsKeyPressed(key, false) : ImGui::IsKeyReleased(key))) {
                client::macros::trigger(macro.bind);
                break;
            }
        }
    }
}

}
