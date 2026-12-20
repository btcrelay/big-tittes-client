#include "modules/hud/replay/Editor.hpp"

#include "modules/Manager.hpp"
#include "modules/hud/replay/Export.hpp"
#include "modules/hud/replay/Footage.hpp"
#include "modules/hud/replay/Recorder.hpp"
#include "modules/hud/replay/Replay.hpp"
#include "platform/Paths.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Canvas.hpp"
#include "rendering/ui/Notification.hpp"
#include "rendering/ui/Theme.hpp"
#include "rendering/ui/Widgets.hpp"

#ifdef _WIN32
#include "rendering/windows/ReplayTexture.hpp"
#endif

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <optional>
#include <cstdio>
#include <cstring>
#include <limits>
#include <numbers>
#include <utility>

namespace bigtittes::replay::editor {
namespace {

constexpr int kPreviewWidth = 640, kPreviewHeight = 360;
namespace canvas = rendering::ui::canvas;
namespace theme = rendering::ui::theme;
namespace widgets = rendering::ui::widgets;
using canvas::at;
using canvas::u;
using canvas::Font;

constexpr ImVec4 kTextMuted = {0.64F, 0.64F, 0.64F, 1};
constexpr ImVec4 kTextError = {1, 0.58F, 0.51F, 1};
constexpr const char* kModes[]{"First person", "Follow", "Free camera", "Camera path"};
enum class Inspector { camera, markers, range };
using Replay = client::feature::impl::overlay::Replay;

struct Studio {
    std::atomic_bool open{false};
    bool dirty = false;
    bool playing = false;
    bool loop = false;
    bool export_popup = false;
    bool status_error = false;
    double cursor = 0;
    float free_speed = 8;
    int resolution = 2;
    int rate = 1;
    int selected_marker = -1;
    Inspector inspector = Inspector::camera;
    float hide_actors_animation = 0;
    float hide_modules_animation = 0;
    std::array<char, 97> title{};
    std::array<char, 81> marker_name{};
    std::array<char, 48> search{};
    std::filesystem::path path;
    std::filesystem::path pending_clip;
    std::vector<ClipInfo> clips;
    Clip clip;
    Scene scene;
    ExportJob export_job;
    std::string status;
    ImTextureData viewport;
    ImTextureData footage_viewport;
    Image footage_image;
    std::uint64_t footage_revision = 0;
    std::uint64_t uploaded_footage_revision = 0;
    const FootageFrame* last_footage = nullptr;
    bool last_hide_modules = false;
    ImGuiContext* texture_context = nullptr;
    double last_time = -1;
    Camera last_camera;
    CameraMode last_mode = CameraMode::count;
    bool last_hide_actors = false;
};

Studio studio;

bool loaded() {
    return !studio.clip.frames.empty();
}

std::filesystem::path folder() {
    const auto root = platform::paths::user_data();
    return root.empty() ? root : root / "Replays";
}

void status(std::string message, bool error = false) {
    studio.status = std::move(message);
    studio.status_error = error;
}

void refresh() {
    const auto root = folder();
    if (root.empty()) {
        status("BigTittes's replay folder is unavailable.", true);
        return;
    }
    std::string error;
    studio.clips = list_clips(root, error);
    if (!error.empty())
        status(std::move(error), true);
}

bool save_edit() {
    if (!loaded() || !studio.dirty)
        return true;
    std::string error;
    if (!save_clip(studio.path, studio.clip, error)) {
        status(std::move(error), true);
        return false;
    }
    studio.dirty = false;
    refresh();
    status("Edits saved");
    return true;
}

std::filesystem::path unique_file(const std::filesystem::path& directory, std::string stem, std::string_view suffix) {
    std::error_code ec;
    auto path = directory / (stem + std::string(suffix));
    for (unsigned i = 2; std::filesystem::exists(path, ec) && !ec; ++i)
        path = directory / (stem + "-" + std::to_string(i) + std::string(suffix));
    return path;
}

std::optional<std::filesystem::path> save_recording() {
    const auto root = folder();
    if (root.empty()) {
        status("BigTittes's replay folder is unavailable.", true);
        return std::nullopt;
    }
    auto clip = capture_recent();
    if (!clip) {
        status("Play a little before saving a replay.", true);
        return std::nullopt;
    }
    const auto path = unique_file(root, std::to_string(clip->created), ".crpl");
    std::string error;
    if (!save_clip(path, *clip, error)) {
        status(std::move(error), true);
        return std::nullopt;
    }
    return path;
}

std::string export_stem() {
    auto title = studio.clip.title;
    for (auto& ch : title) {
        const auto c = static_cast<unsigned char>(ch);
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')))
            ch = '-';
    }
    if (title.size() > 56)
        title.resize(56);
    return title.empty() ? "replay" : title;
}

Time position() {
    return static_cast<Time>(studio.cursor);
}

void seek(double time) {
    studio.cursor = std::clamp(time, 0.0, static_cast<double>(studio.clip.duration()));
}

void set_mode(CameraMode mode) {
    auto& edit = studio.clip.edit;
    if (edit.mode == mode)
        return;
    if (mode == CameraMode::free)
        edit.free_camera = camera_at(edit, evaluate(studio.clip, studio.cursor), studio.cursor);
    edit.mode = mode;
    studio.dirty = true;
}

void set_in() {
    auto& edit = studio.clip.edit;
    edit.in = std::min(position(), edit.out - 1);
    studio.dirty = true;
}

void set_out() {
    auto& edit = studio.clip.edit;
    edit.out = std::clamp(position(), edit.in + 1, studio.clip.duration());
    studio.dirty = true;
}

void playback() {
    studio.playing = !studio.playing;
    const auto& edit = studio.clip.edit;
    if (studio.playing && (studio.cursor < edit.in || studio.cursor >= edit.out))
        seek(edit.in);
}

void stop_playback() {
    studio.playing = false;
    seek(studio.clip.edit.in);
}

void next_frame(bool forwards) {
    studio.playing = false;
    const auto step = [&](const auto& frames) {
        const auto time = [](const auto& frame) { return frame.time; };
        if (forwards) {
            const auto next = std::ranges::upper_bound(frames, studio.cursor, {}, time);
            if (next != frames.end())
                seek(next->time);
        } else {
            const auto next = std::ranges::lower_bound(frames, studio.cursor, {}, time);
            if (next != frames.begin())
                seek(std::prev(next)->time);
        }
    };
    if (use_footage(studio.clip))
        step(studio.clip.footage);
    else
        step(studio.clip.frames);
}

void key_from_view() {
    auto& edit = studio.clip.edit;
    const auto camera = camera_at(edit, evaluate(studio.clip, studio.cursor), studio.cursor);
    if (edit.keys.size() == kMaxKeys && std::ranges::find(edit.keys, position(), &Keyframe::time) == edit.keys.end()) {
        status("This clip has reached its camera key limit.", true);
        return;
    }
    set_key(edit, {position(), camera, Ease::smooth});
    studio.dirty = true;
    status("Camera key saved at " + clock_label(position(), true));
}

void shortcuts() {
    if (!loaded() || ImGui::GetIO().WantTextInput || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
        return;
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
        playback();
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
        next_frame(false);
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow))
        next_frame(true);
    if (ImGui::IsKeyPressed(ImGuiKey_I, false))
        set_in();
    if (ImGui::IsKeyPressed(ImGuiKey_O, false))
        set_out();
    if (ImGui::IsKeyPressed(ImGuiKey_K, false))
        key_from_view();
    if ((ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeySuper) && ImGui::IsKeyPressed(ImGuiKey_S, false))
        save_edit();
}

struct Style {
    Style() {
        ImGui::PushFont(canvas::font(Font::regular), canvas::font_size(1.0F));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {u(8), u(6)});
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {u(5), u(3)});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {u(4), u(3)});
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, u(2));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, u(2));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, u(0.5F));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, u(5));
        const auto color = [](ImGuiCol index, ImU32 value) {
            ImGui::PushStyleColor(index, value);
        };
        color(ImGuiCol_WindowBg, theme::i);
        color(ImGuiCol_PopupBg, theme::i);
        color(ImGuiCol_ChildBg, theme::i);
        color(ImGuiCol_Text, theme::A);
        color(ImGuiCol_TextDisabled, theme::W);
        color(ImGuiCol_Border, theme::y);
        color(ImGuiCol_Separator, theme::s);
        color(ImGuiCol_Button, theme::H);
        color(ImGuiCol_ButtonHovered, theme::y);
        color(ImGuiCol_ButtonActive, theme::R);
        color(ImGuiCol_FrameBg, theme::r);
        color(ImGuiCol_FrameBgHovered, theme::H);
        color(ImGuiCol_FrameBgActive, theme::H);
        color(ImGuiCol_Header, theme::H);
        color(ImGuiCol_HeaderHovered, theme::y);
        color(ImGuiCol_HeaderActive, theme::R);
        color(ImGuiCol_CheckMark, theme::accent().start);
        color(ImGuiCol_SliderGrab, theme::accent().start);
        color(ImGuiCol_SliderGrabActive, theme::accent().end);
        color(ImGuiCol_ScrollbarBg, theme::i);
        color(ImGuiCol_ScrollbarGrab, theme::y);
        color(ImGuiCol_ScrollbarGrabHovered, theme::h);
        color(ImGuiCol_ScrollbarGrabActive, theme::W);
        color(ImGuiCol_TitleBgActive, theme::r);
        color(ImGuiCol_ModalWindowDimBg, theme::rgb(0, 0, 0, 140));
        color(ImGuiCol_PlotHistogram, theme::accent().start);
        color(ImGuiCol_NavCursor, theme::accent().start);
    }
    ~Style() {
        ImGui::PopStyleColor(27);
        ImGui::PopStyleVar(8);
        ImGui::PopFont();
    }
};

void accent_bar(ImDrawList* draw, ImVec2 min, ImVec2 max, float rounding = 0) {
    const int first = draw->VtxBuffer.Size;
    draw->AddRectFilled(min, max, theme::accent().start, rounding);
    theme::shade_accent(draw, first, min.x, max.x);
}

bool primary(const char* label, float min_width = 0) {
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const float label_width = ImGui::CalcTextSize(label).x;
    const float width = std::max(label_width + u(14), min_width);
    const float height = ImGui::GetFrameHeight();
    const bool clicked = ImGui::InvisibleButton(label, {width, height}, ImGuiButtonFlags_EnableNav);
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 max{min.x + width, min.y + height};
    const float label_x = min.x + (width - label_width) * 0.5F;
    if (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) {
        draw->AddRectFilled(min, max, theme::H, u(2));
        canvas::text_mid(draw, Font::regular, 1, label_x, min.y + height * 0.5F, theme::h, label);
    } else {
        accent_bar(draw, min, max, u(2));
        if (ImGui::IsItemHovered())
            draw->AddRectFilled(min, max, theme::s, u(2));
        canvas::text_mid(draw, Font::regular, 1, label_x, min.y + height * 0.5F, theme::accent().text, label);
    }
    return clicked;
}

bool text_tab(const char* label, bool active, ImVec2 min, float height, float scale = 0.9F) {
    const float text_width = canvas::text_width(Font::bold, scale, label);
    const float width = text_width + u(8);
    ImGui::SetCursorScreenPos(min);
    const bool clicked = ImGui::InvisibleButton(label, {width, height}, ImGuiButtonFlags_EnableNav);
    auto* draw = ImGui::GetWindowDrawList();
    const float left = min.x + u(4);
    canvas::text_mid(draw, Font::bold, scale, left, min.y + height * 0.5F,
                     active ? theme::A : ImGui::IsItemHovered() ? theme::A : theme::W, label);
    if (active)
        accent_bar(draw, {left, min.y + height - u(1)}, {left + text_width, min.y + height});
    return clicked;
}

bool icon_button(const char* icon, const char* hint, ImVec2 size, float glyph = 8) {
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(hint, size, ImGuiButtonFlags_EnableNav);
    const bool hovered = ImGui::IsItemHovered();
    auto* draw = ImGui::GetWindowDrawList();
    if (hovered)
        draw->AddRectFilled(min, {min.x + size.x, min.y + size.y}, theme::chip, u(2));
    canvas::image_centered(draw, icon, {min.x + size.x * 0.5F, min.y + size.y * 0.5F}, glyph, glyph,
                           hovered ? theme::A : theme::W);
    if (hovered)
        canvas::tooltip(hint);
    return clicked;
}

bool toggle(const char* label, bool& value, float& animation, float width) {
    ImGui::PushID(label);
    const auto min = ImGui::GetCursorScreenPos();
    const bool changed = widgets::toggle(ImGui::GetWindowDrawList(), label, value, animation, min, width, theme::m);
    ImGui::SetCursorScreenPos(min);
    ImGui::Dummy({0, u(widgets::toggle_height)});
    ImGui::PopID();
    return changed;
}

bool slider(const char* label, float& value, double minimum, double maximum, double step, const char* suffix) {
    ImGui::PushID(label);
    const auto min = ImGui::GetCursorScreenPos();
    double next = value;
    const bool changed = widgets::slider(ImGui::GetWindowDrawList(), label, next, minimum, maximum, step, suffix, min,
                                         ImGui::GetContentRegionAvail().x, theme::m);
    if (changed)
        value = static_cast<float>(next);
    ImGui::SetCursorScreenPos(min);
    ImGui::Dummy({0, u(widgets::slider_height)});
    ImGui::PopID();
    return changed;
}

void library() {
    if (!ImGui::BeginPopup("Replay library"))
        return;

    constexpr float width = 145;
    ImGui::SetNextItemWidth(u(width));
    ImGui::InputTextWithHint("##search_replays", "Find a clip", studio.search.data(), studio.search.size());

    // Opening a clip can save edits and refresh the list. Defer it until the iterator is gone.
    std::filesystem::path selected;
    const auto matches = [](const ClipInfo& clip) {
        return !studio.search[0] || clip.title.find(studio.search.data()) != std::string::npos;
    };
    const auto match_count = std::ranges::count_if(studio.clips, matches);
    const auto visible_rows = std::clamp(static_cast<float>(match_count), 1.0F, 5.0F);
    ImGui::BeginChild("Saved clips", {u(width), u(18 * visible_rows)}, ImGuiChildFlags_None);
    for (const auto& clip : studio.clips) {
        if (!matches(clip))
            continue;
        const auto id = clip.path.string();
        ImGui::PushID(id.c_str());
        const auto min = ImGui::GetCursorScreenPos();
        const float row_width = ImGui::GetContentRegionAvail().x;
        if (ImGui::Selectable("##clip", studio.path == clip.path, ImGuiSelectableFlags_NoAutoClosePopups,
                              {row_width, u(15)}))
            selected = clip.path;
        const auto length = clock_label(clip.duration);
        const float midpoint = min.y + u(7.5F);
        const float length_x = min.x + row_width - u(4) - canvas::text_width(Font::regular, 0.85F, length);
        auto* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(min, {length_x - u(5), min.y + u(15)}, true);
        canvas::text_mid(draw, Font::regular, 0.95F, min.x + u(4), midpoint, theme::A, clip.title);
        draw->PopClipRect();
        canvas::text_mid(draw, Font::regular, 0.85F, length_x, midpoint, theme::W, length);
        ImGui::PopID();
    }
    if (match_count == 0)
        ImGui::TextColored(kTextMuted, "%s", studio.clips.empty() ? "No saved clips" : "No matching clips");
    ImGui::EndChild();
    if (!selected.empty() && save_edit() && open_clip(selected))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void record_button(Replay& feature, const RecordStatus& capture) {
    if (!capture.enabled) {
        close();
        if (studio.open)
            return;
        feature.set_enabled(true);
        rendering::set_menu_visible(false);
        rendering::ui::notification::push(rendering::ui::notification::Kind::info, "Recording started",
                                          "Open Replay Studio to stop and save.");
        return;
    }
    if (!capture.length) {
        feature.set_enabled(false);
        status("Recording stopped");
        return;
    }
    if (!save_edit())
        return;
    if (const auto path = save_recording()) {
        feature.set_enabled(false);
        studio.pending_clip = *path;
        refresh();
        if (open_clip(*path)) {
            studio.pending_clip.clear();
            status("Recording saved");
        }
    }
}

void header(ImVec2 origin, ImVec2 end) {
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(origin, {end.x, origin.y + u(40)}, theme::r, u(2), ImDrawFlags_RoundCornersTop);
    draw->AddRectFilled({origin.x, origin.y + u(39)}, {end.x, origin.y + u(39.5F)}, theme::s);
    canvas::logo(draw, at(origin, 8, 6), 8);
    ImGui::SetCursorScreenPos({end.x - u(20), origin.y + u(3)});
    if (icon_button("newclose", "Close Replay Studio", {u(15), u(14)}, 11))
        close();

    const float title_width = canvas::text_width(Font::bold, 0.9F, "Replay Studio");
    canvas::text_mid(draw, Font::bold, 0.9F, origin.x + u(8), origin.y + u(28.5F), theme::A, "Replay Studio");
    accent_bar(draw, at(origin, 8, 38), {origin.x + u(8) + title_width, origin.y + u(39)});
    if (text_tab("Open clip", false, at(origin, 77, 18), u(21))) {
        ImGui::SetNextWindowPos(at(origin, 81, 40), ImGuiCond_Appearing);
        ImGui::OpenPopup("Replay library");
    }
    library();

    auto* feature = client::feature::Manager::instance().find<Replay>();
    const auto capture = recording_status();
    const char* record = capture.enabled ? (capture.length ? "Stop & save" : "Stop recording") : "Start recording";
    const bool show_export = loaded();
    const float export_width = show_export ? ImGui::CalcTextSize("Export").x + u(10) : 0;
    const float record_width = ImGui::CalcTextSize(record).x + u(14);
    const float record_x = end.x - u(8) - export_width - (show_export ? u(5) : 0) - record_width;
    if (capture.enabled) {
        const auto buffer = "Buffered " + clock_label(capture.length);
        const float x = record_x - u(8) - canvas::text_width(Font::regular, 0.9F, buffer);
        canvas::text_mid(draw, Font::regular, 0.9F, x, origin.y + u(28), theme::W, buffer);
    }
    ImGui::SetCursorScreenPos({record_x, origin.y + u(20)});
    ImGui::BeginDisabled(!feature || feature->broken());
    if (primary(record))
        record_button(*feature, capture);
    ImGui::EndDisabled();
    if (!studio.open)
        return;

    if (show_export) {
        ImGui::SetCursorScreenPos({end.x - u(8) - export_width, origin.y + u(20)});
        if (ImGui::Button("Export", {export_width, 0}))
            studio.export_popup = true;
    }
}

bool same_camera(const Camera& a, const Camera& b) {
    return a.position == b.position && a.pitch == b.pitch && a.yaw == b.yaw && a.fov == b.fov;
}

void upload(ImTextureData& texture, const Image& image, int width, int height) {
    studio.texture_context = ImGui::GetCurrentContext();
    if (!texture.Pixels) {
        texture.Create(ImTextureFormat_RGBA32, width, height);
        ImGui::RegisterUserTexture(&texture);
    }
    const auto row_bytes = static_cast<std::size_t>(image.width) * sizeof(Color);
    for (int y = 0; y < image.height; ++y)
        std::memcpy(texture.GetPixelsAt(0, y), image.pixels.data() + y * image.width, row_bytes);
    if (texture.Status == ImTextureStatus_OK) {
        const ImTextureRect full{0, 0, static_cast<unsigned short>(image.width),
                                 static_cast<unsigned short>(image.height)};
        texture.UpdateRect = full;
        texture.Updates.resize(0);
        texture.Updates.push_back(full);
        texture.SetStatus(ImTextureStatus_WantUpdates);
    }
}

void native_view(ImDrawList* draw, ImVec2 start, ImVec2 end) {
    const auto* frame = footage_at(studio.clip, studio.cursor);
    const bool hide_modules = studio.clip.edit.hide_modules;
    if (frame && (frame != studio.last_footage || hide_modules != studio.last_hide_modules)) {
        studio.last_footage = nullptr;
        if (decode_footage(*frame, hide_modules, studio.footage_image)) {
            ++studio.footage_revision;
            studio.last_footage = frame;
            studio.last_hide_modules = hide_modules;
        }
    }
    if (frame && frame == studio.last_footage) {
        const auto& image = studio.footage_image;
        ImTextureRef texture;
#ifdef _WIN32
        texture = ImTextureRef(rendering::replay_texture(image, studio.footage_revision));
#endif
        if (texture.GetTexID() == ImTextureID_Invalid) {
            if (studio.uploaded_footage_revision != studio.footage_revision) {
                upload(studio.footage_viewport, image, kFootageWidth, kFootageHeight);
                studio.uploaded_footage_revision = studio.footage_revision;
            }
            texture = studio.footage_viewport.GetTexRef();
        }
        const float scale = std::min((end.x - start.x) / image.width, (end.y - start.y) / image.height);
        const ImVec2 margin{(end.x - start.x - image.width * scale) * 0.5F,
                            (end.y - start.y - image.height * scale) * 0.5F};
        const ImVec2 uv{static_cast<float>(image.width) / kFootageWidth,
                        static_cast<float>(image.height) / kFootageHeight};
        draw->AddRectFilled(start, end, theme::r, u(2));
        draw->AddImageRounded(texture, {start.x + margin.x, start.y + margin.y},
                              {end.x - margin.x, end.y - margin.y}, {0, 0}, uv, theme::white, u(2));
        draw->AddRect(start, end, theme::s, u(2));
    } else {
        draw->AddRectFilled(start, end, theme::r, u(2));
        constexpr std::string_view message = "No recorded frame at this point";
        const float x = (start.x + end.x - canvas::text_width(Font::regular, 1, message)) * 0.5F;
        canvas::text_mid(draw, Font::regular, 1, x, (start.y + end.y) * 0.5F, theme::Z, message);
    }
}

void move_camera() {
    if (studio.clip.edit.mode != CameraMode::free || ImGui::GetIO().WantTextInput)
        return;
    auto& camera = studio.clip.edit.free_camera;
    const auto& io = ImGui::GetIO();
    if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0) || ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2)) {
        camera.yaw = std::remainder(camera.yaw + io.MouseDelta.x * 0.28F, 360.0F);
        camera.pitch = std::clamp(camera.pitch + io.MouseDelta.y * 0.28F, -89.0F, 89.0F);
        studio.dirty = true;
    }
    if (io.MouseWheel)
        studio.free_speed = std::clamp(studio.free_speed * std::pow(1.24F, io.MouseWheel), 1.0F, 60.0F);
    const float yaw = camera.yaw * std::numbers::pi_v<float> / 180;
    const Vec3 forward{-std::sin(yaw), 0, std::cos(yaw)}, right{-std::cos(yaw), 0, -std::sin(yaw)};
    auto input = [](ImGuiKey a, ImGuiKey b) {
        return static_cast<float>(ImGui::IsKeyDown(a)) - static_cast<float>(ImGui::IsKeyDown(b));
    };
    const auto delta = forward * input(ImGuiKey_W, ImGuiKey_S) + right * input(ImGuiKey_D, ImGuiKey_A) +
        Vec3{0, input(ImGuiKey_E, ImGuiKey_Q), 0};
    if (!delta.is_zero()) {
        camera.position += delta.normalized() * (studio.free_speed * std::min(io.DeltaTime, 0.055F));
        camera.position = camera.position.max({-32000000, -8192, -32000000}).min({32000000, 8192, 32000000});
        studio.dirty = true;
    }
}

void viewer(ImVec2 available) {
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const ImVec2 end{start.x + available.x, start.y + available.y};
    auto* draw = ImGui::GetWindowDrawList();
    if (!loaded()) {
        draw->AddRectFilled(start, end, theme::r, u(2));
        const float mid = start.y + available.y * 0.48F;
        constexpr const char* title = "Open a replay";
        canvas::text_mid(draw, Font::bold, 1.25F,
                         start.x + (available.x - canvas::text_width(Font::bold, 1.25F, title)) * 0.5F,
                         mid, theme::A, title);
        constexpr const char* hint = "Start recording or open a saved clip.";
        canvas::text_mid(draw, Font::regular, 0.9F,
                         start.x + (available.x - canvas::text_width(Font::regular, 0.9F, hint)) * 0.5F,
                         mid + u(14), theme::W, hint);
        ImGui::Dummy(available);
        return;
    }

    ImGui::InvisibleButton("Camera surface", available,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    if (use_footage(studio.clip)) {
        native_view(draw, start, end);
        return;
    }
    if (ImGui::IsItemHovered() || ImGui::IsItemActive())
        move_camera();

    const auto frame = evaluate(studio.clip, studio.cursor);
    const auto camera = camera_at(studio.clip.edit, frame, studio.cursor);
    if (studio.last_time != studio.cursor || !same_camera(studio.last_camera, camera) ||
        studio.last_mode != studio.clip.edit.mode || studio.last_hide_actors != studio.clip.edit.hide_actors ||
        studio.texture_context != ImGui::GetCurrentContext()) {
        studio.scene.seek(position());
        const auto& image = studio.scene.render(frame, camera, kPreviewWidth, kPreviewHeight,
                                                studio.clip.edit.mode == CameraMode::pov, studio.clip.edit.hide_actors);
        upload(studio.viewport, image, image.width, image.height);
        studio.last_time = studio.cursor;
        studio.last_camera = camera;
        studio.last_mode = studio.clip.edit.mode;
        studio.last_hide_actors = studio.clip.edit.hide_actors;
    }
    draw->AddImageRounded(studio.viewport.GetTexRef(), start, end, {0, 0}, {1, 1}, theme::white, u(2));
    draw->AddRect(start, end, theme::s, u(2));
    if (studio.clip.edit.mode == CameraMode::free && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
        canvas::tooltip("Drag to look  ·  WASD move  ·  Q / E altitude");

}

ImU32 marker_color(MarkerKind kind) {
    switch (kind) {
    case MarkerKind::attack:
        return IM_COL32(240, 114, 100, 255);
    case MarkerKind::jump:
        return IM_COL32(126, 212, 148, 255);
    case MarkerKind::block:
        return IM_COL32(230, 187, 111, 255);
    default:
        return theme::Z;
    }
}

void timeline() {
    auto& clip = studio.clip;
    const auto duration = clip.duration();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float width = std::max(1.0F, ImGui::GetContentRegionAvail().x);
    const float height = u(27);
    const float padding = u(6);
    const float travel = width - padding * 2;
    ImGui::InvisibleButton("Seek timeline", {width, height});
    const bool interactive = ImGui::IsItemHovered() || ImGui::IsItemActive();
    const auto x = [&](Time time) {
        return start.x + padding + travel * (static_cast<float>(time) / duration);
    };
    if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        studio.playing = false;
        const auto value = std::clamp((ImGui::GetIO().MousePos.x - start.x - padding) / travel, 0.0F, 1.0F);
        seek(value * duration);
    }

    auto* draw = ImGui::GetWindowDrawList();
    const float top = start.y + u(12);
    const float bottom = start.y + height - u(2);
    draw->AddRectFilled(start, {start.x + width, start.y + height}, theme::r, u(2));
    draw->AddRectFilled({x(0), top}, {x(duration), bottom}, theme::m, u(1.5F));
    const auto& edit = clip.edit;
    draw->AddRectFilled({x(edit.in), top}, {x(edit.out), bottom}, theme::H, u(1.5F));
    accent_bar(draw, {x(edit.in), top}, {x(edit.out), top + u(0.7F)});
    for (const Time edge : {edit.in, edit.out})
        draw->AddLine({x(edge), top}, {x(edge), bottom}, theme::W, u(0.65F));

    const Time step = duration < 5000 ? 1000 : duration < 24000 ? 2000 : duration < 60000 ? 5000 : 10000;
    for (Time tick = 0; tick <= duration; tick += step / 4) {
        const float tick_x = x(tick);
        const bool major = tick % step == 0;
        draw->AddLine({tick_x, top}, {tick_x, top + u(major ? 3 : 1.5F)}, major ? theme::W : theme::y);
        if (major) {
            const auto label = clock_label(tick);
            const float label_x = std::min(tick_x, x(duration) - canvas::text_width(Font::regular, 0.75F, label));
            canvas::text(draw, Font::regular, 0.75F, {label_x, start.y + u(2)}, theme::W, label);
        }
    }
    for (const auto& entry : clip.markers) {
        const float marker_x = x(entry.time);
        const float y = top + u(4);
        draw->AddTriangleFilled({marker_x - u(2), y}, {marker_x + u(2), y}, {marker_x, y + u(3.5F)},
                                marker_color(entry.kind));
        if (interactive && std::abs(ImGui::GetIO().MousePos.x - marker_x) < u(3) &&
            std::abs(ImGui::GetIO().MousePos.y - y) < u(4))
            canvas::tooltip(entry.label + " · " + clock_label(entry.time, true));
    }
    for (const auto& key : edit.keys) {
        const float key_x = x(key.time), y = bottom - u(3.5F), r = u(2.5F);
        const float fraction = static_cast<float>(key.time) / duration;
        draw->AddQuadFilled({key_x, y - r}, {key_x + r, y}, {key_x, y + r}, {key_x - r, y},
                            theme::accent_at(fraction));
    }
    const auto playhead = x(position());
    draw->AddRectFilled({playhead - u(1.6F), top - u(2)}, {playhead + u(1.6F), top + u(1.2F)}, theme::white, u(0.6F));
    draw->AddLine({playhead, top}, {playhead, bottom + u(0.5F)}, theme::white, u(0.8F));
}

void transport() {
    const auto start = ImGui::GetCursorScreenPos();
    const float end = start.x + ImGui::GetContentRegionAvail().x;
    const float play_width = ImGui::CalcTextSize("Pause").x + u(14);
    if (primary(studio.playing ? "Pause" : "Play", play_width))
        playback();
    if (ImGui::IsItemHovered())
        canvas::tooltip("Play or pause (Space)");
    ImGui::SameLine();
    if (ImGui::Button("Stop"))
        stop_playback();
    if (ImGui::IsItemHovered())
        canvas::tooltip("Return to the start of the selected range");
    ImGui::SameLine(0, u(8));
    if (ImGui::ArrowButton("Previous frame", ImGuiDir_Left))
        next_frame(false);
    if (ImGui::IsItemHovered())
        canvas::tooltip("Previous frame (Left Arrow)");
    ImGui::SameLine();
    if (ImGui::ArrowButton("Next frame", ImGuiDir_Right))
        next_frame(true);
    if (ImGui::IsItemHovered())
        canvas::tooltip("Next frame (Right Arrow)");
    ImGui::SameLine(0, u(8));
    ImGui::AlignTextToFramePadding();
    const auto time = clock_label(position(), true) + " / " + clock_label(studio.clip.duration());
    ImGui::TextColored(kTextMuted, "%s", time.c_str());
    const float loop_width =
        ImGui::CalcTextSize("Loop").x + ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
    ImGui::SetCursorScreenPos({end - loop_width, start.y});
    ImGui::Checkbox("Loop", &studio.loop);
}

void clip_bar(float width) {
    const auto min = ImGui::GetCursorScreenPos();
    const float save_width = ImGui::CalcTextSize("Save edits").x + u(10);
    const float title_width = studio.dirty ? width - save_width - u(4) : width;
    ImGui::SetNextItemWidth(title_width);
    ImGui::PushFont(canvas::font(Font::bold), canvas::font_size(1.10F));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, theme::m);
    if (ImGui::InputTextWithHint("##clip_title", "Clip title", studio.title.data(), studio.title.size()) &&
        studio.title[0] != 0) {
        studio.clip.title = studio.title.data();
        studio.dirty = true;
    }
    ImGui::PopStyleColor();
    ImGui::PopFont();
    if (ImGui::IsItemHovered())
        canvas::tooltip("Rename clip");
    if (studio.dirty && title_width < width) {
        ImGui::SetCursorScreenPos({min.x + width - save_width, min.y});
        if (ImGui::Button("Save edits", {save_width, u(16.6F)}))
            save_edit();
    }
}

void camera_panel(ImVec2 size) {
    const auto min = ImGui::GetCursorScreenPos();
    auto* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(min, {min.x + size.x, min.y + size.y}, theme::m, u(2));
    draw->AddRectFilled({min.x, min.y + u(18)}, {min.x + size.x, min.y + u(18.5F)}, theme::s);

    constexpr const char* names[]{"Camera", "Markers", "Range"};
    float x = min.x + u(2);
    for (int i = 0; i < IM_ARRAYSIZE(names); ++i) {
        const auto tab = static_cast<Inspector>(i);
        if (text_tab(names[i], studio.inspector == tab, {x, min.y}, u(18)))
            studio.inspector = tab;
        x += canvas::text_width(Font::bold, 0.9F, names[i]) + u(13);
    }
    ImGui::SetCursorScreenPos({min.x + u(5), min.y + u(23)});
    ImGui::BeginChild("Inspector", {size.x - u(10), size.y - u(28)}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground);
    auto& edit = studio.clip.edit;
    if (studio.inspector == Inspector::camera) {
        int mode = static_cast<int>(edit.mode);
        const char* modes[IM_ARRAYSIZE(kModes)];
        std::copy(std::begin(kModes), std::end(kModes), modes);
        if (studio.clip.footage.size() >= 2)
            modes[0] = "Recorded POV";
        ImGui::SetNextItemWidth(-1);
        if (ImGui::Combo("##camera_mode", &mode, modes, IM_ARRAYSIZE(modes)))
            set_mode(static_cast<CameraMode>(mode));
        if (use_footage(studio.clip)) {
            studio.dirty |= toggle("Hide module overlays", edit.hide_modules, studio.hide_modules_animation,
                                   ImGui::GetContentRegionAvail().x);
        }
        if (edit.mode == CameraMode::follow) {
            const auto frame = evaluate(studio.clip, studio.cursor);
            const auto label = edit.subject == 0 ? std::string("You") : "Actor " + std::to_string(edit.subject);
            ImGui::SetNextItemWidth(-1);
            if (ImGui::BeginCombo("##follow_target", label.c_str())) {
                for (const auto& actor : frame.actors) {
                    if (actor.kind == ActorKind::item)
                        continue;
                    const auto name = actor.id == 0 ? std::string("You") : "Actor " + std::to_string(actor.id);
                    if (ImGui::Selectable(name.c_str(), edit.subject == actor.id)) {
                        edit.subject = actor.id;
                        studio.dirty = true;
                    }
                }
                ImGui::EndCombo();
            }
        }
        if (edit.mode == CameraMode::free) {
            studio.dirty |= slider("Field of view", edit.free_camera.fov, 30, 110, 1, "deg");
            if (ImGui::Button("Use POV position", {-1, 0})) {
                edit.free_camera = evaluate(studio.clip, studio.cursor).pov;
                studio.dirty = true;
            }
        }
        if (!use_footage(studio.clip)) {
            studio.dirty |= toggle("Hide actors", edit.hide_actors, studio.hide_actors_animation,
                                   ImGui::GetContentRegionAvail().x);
        }
        ImGui::Separator();
        ImGui::PushFont(canvas::font(Font::bold), canvas::font_size(1));
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Camera keys");
        ImGui::PopFont();
        ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize("+ Add").x - u(10));
        if (ImGui::Button("+ Add"))
            key_from_view();
        for (std::size_t i = 0; i < edit.keys.size();) {
            auto& key = edit.keys[i];
            ImGui::PushID(static_cast<int>(key.time));
            const float row_end = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
            const auto time = clock_label(key.time, true);
            ImGui::PushFont(canvas::font(Font::regular), canvas::font_size(0.85F));
            const float time_width = ImGui::CalcTextSize("00:00.000").x + u(12);
            if (ImGui::Button(time.c_str(), {time_width, u(16)})) {
                seek(key.time);
                studio.playing = false;
                edit.mode = CameraMode::free;
                edit.free_camera = key.camera;
                studio.dirty = true;
            }
            ImGui::SameLine();
            const char* eases[]{"Linear", "Smooth", "Cut"};
            int ease = static_cast<int>(key.ease);
            ImGui::SetNextItemWidth(row_end - ImGui::GetCursorScreenPos().x - u(17));
            if (ImGui::Combo("##ease", &ease, eases, IM_ARRAYSIZE(eases))) {
                key.ease = static_cast<Ease>(ease);
                studio.dirty = true;
            }
            ImGui::SameLine();
            const bool remove = icon_button("newtrash", "Remove camera key", {u(13), u(16)}, 7);
            ImGui::PopFont();
            ImGui::PopID();
            if (remove) {
                edit.keys.erase(edit.keys.begin() + static_cast<std::ptrdiff_t>(i));
                studio.dirty = true;
            } else {
                ++i;
            }
        }
    } else if (studio.inspector == Inspector::markers) {
        ImGui::SetNextItemWidth(-1);
        ImGui::InputTextWithHint("##marker_name", "Marker label", studio.marker_name.data(),
                                 studio.marker_name.size());
        if (ImGui::Button("Add at playhead", {-1, 0}) && studio.clip.markers.size() < kMaxMarkers) {
            const Marker entry{position(), MarkerKind::manual,
                               studio.marker_name[0] ? studio.marker_name.data() : "Moment"};
            auto at = std::ranges::upper_bound(studio.clip.markers, entry.time, {}, &Marker::time);
            studio.selected_marker = static_cast<int>(at - studio.clip.markers.begin());
            studio.clip.markers.insert(at, entry);
            studio.marker_name[0] = 0;
            studio.dirty = true;
        }
        for (std::size_t i = 0; i < studio.clip.markers.size(); ++i) {
            const auto& entry = studio.clip.markers[i];
            ImGui::PushID(static_cast<int>(i));
            const auto label = clock_label(entry.time) + "   " + entry.label;
            if (ImGui::Selectable(label.c_str(), studio.selected_marker == static_cast<int>(i))) {
                studio.selected_marker = static_cast<int>(i);
                seek(entry.time);
                studio.playing = false;
            }
            ImGui::PopID();
        }
        if (studio.selected_marker >= 0 && ImGui::Button("Remove selected marker", {-1, 0})) {
            studio.clip.markers.erase(studio.clip.markers.begin() + studio.selected_marker);
            studio.selected_marker = -1;
            studio.dirty = true;
        }
    } else {
        ImGui::TextUnformatted("Export range");
        ImGui::TextColored(kTextMuted, "%s – %s", clock_label(edit.in, true).c_str(),
                           clock_label(edit.out, true).c_str());
        if (ImGui::Button("Set start"))
            set_in();
        ImGui::SameLine();
        if (ImGui::Button("Set end"))
            set_out();
        if (ImGui::Button("Reset range", {-1, 0})) {
            edit.in = 0;
            edit.out = studio.clip.duration();
            studio.dirty = true;
        }
        studio.dirty |= slider("Playback speed", edit.speed, 0.25, 2.0, 0.05, "×");
    }
    ImGui::EndChild();
}

void exports() {
    if (std::exchange(studio.export_popup, false))
        ImGui::OpenPopup("Export replay");
    if (!ImGui::BeginPopupModal("Export replay", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;

    constexpr const char* sizes[]{"480p", "720p", "1080p"};
    constexpr const char* rates[]{"30 FPS", "60 FPS"};
    ImGui::TextUnformatted("Video export");
    ImGui::TextColored(kTextMuted, "H.264 video (.mp4) · %s to %s", clock_label(studio.clip.edit.in, true).c_str(),
                       clock_label(studio.clip.edit.out, true).c_str());
    ImGui::SetNextItemWidth(u(82));
    ImGui::Combo("Resolution", &studio.resolution, sizes, IM_ARRAYSIZE(sizes));
    ImGui::SetNextItemWidth(u(82));
    ImGui::Combo("Frame rate", &studio.rate, rates, IM_ARRAYSIZE(rates));
    const auto running = studio.export_job.state();
    const auto root = folder();
    const auto destination = root / "Exports";
    ImGui::BeginDisabled(running.running || root.empty());
    if (primary("Export MP4")) {
        constexpr std::array widths{854, 1280, 1920}, heights{480, 720, 1080};
        const auto path = unique_file(destination, export_stem(), ".mp4");
        studio.export_job.start(path, studio.clip,
                                {widths[studio.resolution], heights[studio.resolution], studio.rate ? 60 : 30});
    }
    ImGui::SameLine();
    if (ImGui::Button("Save PNG still")) {
        const auto path = unique_file(destination, export_stem() + "-" + std::to_string(position()), ".png");
        const auto& edit = studio.clip.edit;
        std::string error;
        bool written = false;
        if (use_footage(studio.clip)) {
            Image image;
            const auto* frame = footage_at(studio.clip, studio.cursor);
            if (frame && decode_footage(*frame, edit.hide_modules, image))
                written = save_still(path, image, error);
            else
                error = "No recorded frame at this point.";
        } else {
            const auto sample = evaluate(studio.clip, studio.cursor);
            const auto camera = camera_at(edit, sample, studio.cursor);
            studio.scene.seek(position());
            written = save_still(path, studio.scene.render(sample, camera, 1280, 720, edit.mode == CameraMode::pov,
                                                            edit.hide_actors), error);
        }
        if (written)
            status("Still saved · " + path.filename().string());
        else
            status(std::move(error), true);
    }
    ImGui::EndDisabled();
    if (running.running) {
        ImGui::ProgressBar(running.progress, {-1, 4}, "");
        if (ImGui::Button("Cancel export"))
            studio.export_job.cancel();
        ImGui::SameLine();
    } else if (!running.message.empty()) {
        ImGui::TextUnformatted(running.message.c_str());
    }
    if (ImGui::Button("Copy export folder"))
        ImGui::SetClipboardText(destination.string().c_str());
    ImGui::SameLine();
    if (ImGui::Button("Done"))
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

}

void open() {
    refresh();
    studio.open = true;
    if (!studio.pending_clip.empty()) {
        if (save_edit() && open_clip(studio.pending_clip))
            studio.pending_clip.clear();
    } else if (!loaded() && !studio.clips.empty()) {
        open_clip(studio.clips.front().path);
    }
}

void close() {
    if (save_edit()) {
        studio.open = false;
        studio.playing = false;
    }
}

bool is_open() {
    return studio.open;
}

bool open_clip(const std::filesystem::path& path) {
    Clip clip;
    std::string error;
    if (!load_clip(path, clip, error)) {
        status(std::move(error), true);
        return false;
    }
    trim_capture_gaps(clip);
    studio.clip = std::move(clip);
    studio.scene.load(studio.clip);
    studio.path = path;
    studio.dirty = false;
    studio.playing = false;
    studio.selected_marker = -1;
    studio.last_time = -1;
    studio.last_footage = nullptr;
    studio.open = true;
    seek(studio.clip.edit.in);
    std::snprintf(studio.title.data(), studio.title.size(), "%s", studio.clip.title.c_str());
    status({});
    return true;
}

bool save_recent() {
    if (const auto path = save_recording()) {
        studio.pending_clip = *path;
        rendering::ui::notification::push(rendering::ui::notification::Kind::info, "Replay", "Saved to Replay Studio");
        return true;
    }
    rendering::ui::notification::push(rendering::ui::notification::Kind::warning, "Replay", studio.status);
    return false;
}

void draw() {
    if (!studio.open)
        return;
    canvas::fit_to_display(true);
    theme::sync();
    constexpr float width = 550, height = 359;
    const auto display = ImGui::GetIO().DisplaySize;
    canvas::set_unit(std::min({canvas::unit(), display.x / (width + 20), display.y / (height + 20)}));
    const Style style;

    const ImVec2 size{u(width), u(height)};
    ImGui::SetNextWindowPos({display.x * 0.5F, display.y * 0.5F}, ImGuiCond_Always, {0.5F, 0.5F});
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    if (!ImGui::Begin("Replay Studio##main", nullptr, flags)) {
        ImGui::End();
        return;
    }

    const auto origin = ImGui::GetWindowPos();
    const auto end = at(origin, width, height);
    ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, display, theme::rgb(0, 0, 0, 165));
    canvas::frame_body(ImGui::GetWindowDrawList(), origin, end, theme::i, 2);
    header(origin, end);
    if (!studio.open) {
        ImGui::End();
        return;
    }

    if (studio.playing) {
        studio.cursor += ImGui::GetIO().DeltaTime * 1000 * studio.clip.edit.speed;
        if (studio.cursor >= studio.clip.edit.out) {
            seek(studio.loop ? studio.clip.edit.in + std::fmod(studio.cursor - studio.clip.edit.in,
                                                              studio.clip.edit.out - studio.clip.edit.in)
                             : studio.clip.edit.out);
            studio.playing = studio.loop;
        }
    }
    shortcuts();
    constexpr float viewer_width = 396;
    constexpr float viewer_height = viewer_width * 9 / 16;
    constexpr float content_width = width - 16;
    if (loaded()) {
        ImGui::SetCursorScreenPos(at(origin, 8, 46));
        clip_bar(u(viewer_width));
        ImGui::SetCursorScreenPos(at(origin, 8, 66));
        viewer({u(viewer_width), u(viewer_height)});
        ImGui::SetCursorScreenPos(at(origin, 411, 46));
        camera_panel({u(131), u(20 + viewer_height)});
        ImGui::SetCursorScreenPos(at(origin, 8, 66 + viewer_height + 5));
        timeline();
        ImGui::SetCursorScreenPos(at(origin, 8, 66 + viewer_height + 35));
        transport();
        exports();
    } else {
        ImGui::SetCursorScreenPos(at(origin, (width - viewer_width) * 0.5F, 59));
        viewer({u(viewer_width), u(viewer_height)});
    }
    const auto status_min = at(origin, 8, 66 + viewer_height + 53);
    const auto job = studio.export_job.state();
    if (!studio.status.empty() || !job.message.empty() || job.running) {
        const auto message = job.running
            ? job.message + (job.progress > 0 ? " · " + std::to_string(static_cast<int>(job.progress * 100)) + "%" : "")
            : studio.status.empty() ? job.message : studio.status;
        auto* draw = ImGui::GetWindowDrawList();
        draw->PushClipRect(status_min, {status_min.x + u(content_width), end.y}, true);
        canvas::text(draw, Font::regular, 0.75F, status_min,
                     studio.status_error && !job.running ? ImGui::ColorConvertFloat4ToU32(kTextError) : theme::W,
                     message);
        draw->PopClipRect();
    }
    ImGui::End();
}

void release_viewport() {
    studio.last_footage = nullptr;
    studio.footage_image = {};
    studio.uploaded_footage_revision = 0;
    if (studio.texture_context == ImGui::GetCurrentContext() && studio.texture_context != nullptr) {
        for (auto* texture : {&studio.viewport, &studio.footage_viewport}) {
            if (texture->Pixels) {
                ImGui::UnregisterUserTexture(texture);
                texture->DestroyPixels();
            }
        }
        studio.texture_context = nullptr;
    }
}

void stop() {
    studio.export_job.stop();
    studio.open = false;
}

}
