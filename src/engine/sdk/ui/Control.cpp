#include "engine/sdk/ui/Control.hpp"

#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/abi/String.hpp"
#include "engine/sdk/Layout.hpp"

#include <cstring>

namespace bigtittes::engine::sdk::ui {
namespace {

// 26.52 UIControl, 0x160 bytes, found by walking the live hud tree
constexpr std::uintptr_t kFlags = layout::Control::Flags;
constexpr std::uint8_t kVisible = layout::Control::Visible;
constexpr std::uintptr_t kName = layout::Control::Name;
constexpr std::uintptr_t kChildren = layout::Control::Children;
constexpr std::uintptr_t kComponents = layout::Control::Components;
constexpr std::uintptr_t kLabelBinding = layout::Control::LabelBinding;
constexpr std::uintptr_t kLabelText = layout::Control::LabelText;
constexpr std::size_t kMaxChildren = 512;
constexpr std::size_t kMaxComponents = 16;

// ScreenView -> +0x50 screen definition (name at +0x228), +0x70 -> +0x30 -> +0x160 root control
constexpr std::uintptr_t kViewDefinition = layout::Control::ViewDefinition;
constexpr std::uintptr_t kDefinitionName = layout::Control::DefinitionName;
constexpr std::uintptr_t kViewTree = layout::Control::ViewTree;
constexpr std::uintptr_t kTreeHolder = layout::Control::TreeHolder;
constexpr std::uintptr_t kHolderRoot = layout::Control::HolderRoot;

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return entity::read_bytes(address, &value, sizeof(value));
}

}

std::uintptr_t hud_root(std::uintptr_t view) {
    std::uintptr_t definition = 0;
    std::uintptr_t tree = 0;
    std::uintptr_t holder = 0;
    std::uintptr_t root = 0;
    // a target without a known definition offset relies on the root's name alone
    const bool definition_ok = kViewDefinition == 0 ||
        (read(view + kViewDefinition, definition) && definition != 0 &&
         abi::read_string(definition + kDefinitionName) == "hud.hud_screen");
    if (view == 0 || !definition_ok || !read(view + kViewTree, tree) || tree == 0 ||
        !read(tree + kTreeHolder, holder) || holder == 0 || !read(holder + kHolderRoot, root) ||
        name(root) != "hud_screen") {
        return 0;
    }
    return root;
}

std::string screen_name(std::uintptr_t view) {
    std::uintptr_t tree = 0;
    std::uintptr_t holder = 0;
    std::uintptr_t root = 0;
    if (view == 0 || !read(view + kViewTree, tree) || tree == 0 || !read(tree + kTreeHolder, holder) || holder == 0 ||
        !read(holder + kHolderRoot, root)) {
        return {};
    }
    return name(root);
}

std::string name(std::uintptr_t control) {
    return control == 0 ? std::string() : abi::read_string(control + kName);
}

std::vector<std::uintptr_t> children(std::uintptr_t control) {
    std::vector<std::uintptr_t> out;
    std::uintptr_t first = 0;
    std::uintptr_t last = 0;
    if (control == 0 || !read(control + kChildren, first) || !read(control + kChildren + 8, last) || last < first ||
        (last - first) / 16 > kMaxChildren) {
        return out;
    }
    for (std::uintptr_t at = first; at < last; at += 16) {
        std::uintptr_t item = 0;
        if (read(at, item) && item != 0) {
            out.push_back(item);
        }
    }
    return out;
}

std::uintptr_t child(std::uintptr_t control, std::string_view wanted) {
    for (const auto item : children(control)) {
        if (name(item) == wanted) {
            return item;
        }
    }
    return 0;
}

std::uintptr_t find(std::uintptr_t control, std::string_view wanted, int depth) {
    if (control == 0 || depth < 0) {
        return 0;
    }
    for (const auto item : children(control)) {
        if (name(item) == wanted) {
            return item;
        }
        if (const auto found = find(item, wanted, depth - 1)) {
            return found;
        }
    }
    return 0;
}

bool visible(std::uintptr_t control) {
    std::uint8_t flags = 0;
    return control != 0 && read(control + kFlags, flags) && (flags & kVisible) != 0;
}

void set_visible(std::uintptr_t control, bool value) {
    std::uint8_t flags = 0;
    if (control == 0 || !read(control + kFlags, flags)) {
        return;
    }
    flags = value ? static_cast<std::uint8_t>(flags | kVisible) : static_cast<std::uint8_t>(flags & ~kVisible);
    entity::write_bytes(control + kFlags, &flags, 1);
}

std::uintptr_t label_text(std::uintptr_t control) {
    std::uintptr_t first = 0;
    std::uintptr_t last = 0;
    if (control == 0 || !read(control + kComponents, first) || !read(control + kComponents + 8, last) || last < first ||
        (last - first) / 8 > kMaxComponents) {
        return 0;
    }
    for (std::uintptr_t at = first; at < last; at += 8) {
        std::uintptr_t component = 0;
        if (read(at, component) && component != 0 && abi::read_string(component + kLabelBinding).starts_with('#')) {
            return component + kLabelText;
        }
    }
    return 0;
}

}
