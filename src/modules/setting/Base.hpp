#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bigtittes::client::feature {
class Base;
class TargetFilter;
}

namespace bigtittes::client::feature::setting {

enum class Kind {
    boolean,
    color,
    number,
    range,
    mode,
    list,
    text,
    hotbar,
};

class Base {
public:
    Base(feature::Base& owner, std::string id, std::string name, Kind kind);
    virtual ~Base() = default;

    [[nodiscard]] std::string_view id() const {
        return id_;
    }
    [[nodiscard]] std::string_view name() const {
        return name_;
    }
    [[nodiscard]] std::string_view config_key() const {
        return config_key_;
    }
    [[nodiscard]] Kind kind() const {
        return kind_;
    }
    [[nodiscard]] std::string_view description() const {
        return description_;
    }
    void describe(std::string description) {
        description_ = std::move(description);
    }

    void depends_on(const Base& parent, std::vector<int> modes = {}) {
        parent_ = &parent;
        modes_ = std::move(modes);
    }
    [[nodiscard]] bool has_parent() const {
        return parent_ != nullptr;
    }
    [[nodiscard]] bool visible() const {
        if (desktop_only_ && touch_screen) {
            return false;
        }
        return parent_ == nullptr || (parent_->visible() && parent_->enables(modes_));
    }
    // hidden on a touch screen, for settings about keys, the mouse or the scroll wheel
    void desktop_only() {
        desktop_only_ = true;
    }
    // set by the gui once it knows the screen it draws on
    static inline bool touch_screen = false;

    void set_filter(TargetFilter& filter) {
        filter_ = &filter;
    }
    [[nodiscard]] TargetFilter* filter() const {
        return filter_;
    }

    void bind(std::string_view feature_id) {
        config_key_ = std::string(feature_id) + ".settings." + id_;
        load();
    }
    // re-read after the stored profile changed under it
    void reload() {
        load();
    }

protected:
    void register_setting();
    [[nodiscard]] virtual bool enables(const std::vector<int>& modes) const {
        (void)modes;
        return true;
    }
    virtual void load() = 0;

private:
    std::string id_;
    std::string name_;
    std::string config_key_;
    Kind kind_;
    std::string description_;
    feature::Base* owner_;
    const Base* parent_ = nullptr;
    bool desktop_only_ = false;
    TargetFilter* filter_ = nullptr;
    std::vector<int> modes_;
};

}
