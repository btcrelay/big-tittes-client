#pragma once

#include "modules/Category.hpp"
#include "modules/setting/Base.hpp"

#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bigtittes::client::feature {

class Base {
public:
    Base(std::string id, std::string name, Category category);
    virtual ~Base() = default;

    Base(const Base&) = delete;
    Base& operator=(const Base&) = delete;

    [[nodiscard]] std::string_view id() const;
    [[nodiscard]] std::string_view name() const;
    [[nodiscard]] Category category() const;
    [[nodiscard]] bool is_enabled() const;
    [[nodiscard]] int bind() const;
    [[nodiscard]] bool is_favorite() const;
    [[nodiscard]] std::span<setting::Base* const> settings() const;
    // one line about the module, shown when its row is hovered
    [[nodiscard]] std::string_view description() const {
        return description_;
    }
    void describe(std::string description) {
        description_ = std::move(description);
    }

    void set_enabled(bool enabled);
    void set_bind(int key);
    void set_favorite(bool favorite);
    // the stored profile was swapped: take bind, favorite, settings and (when asked) the enabled state from it
    void reload(bool enabled_state);

    virtual void render() {
    }
    // false hides the module from the menus where it can't do anything (e.g. singleplayer-only ones on a server)
    // stop any thread the feature owns: bigtittes is about to unload, and its destructor runs under the loader lock
    // where joining a thread deadlocks
    virtual void on_unload() {
    }
    [[nodiscard]] virtual bool available() const {
        return true;
    }
    // a hook site it needs doesn't match this game build: it stays off, out of the menus, and won't switch on
    void mark_broken();
    [[nodiscard]] bool broken() const {
        return broken_;
    }
    // grey text after the name in the text gui: basic mode shows simple_suffix, extended prefers detailed_suffix
    [[nodiscard]] virtual std::string simple_suffix() const {
        return {};
    }
    [[nodiscard]] virtual std::string detailed_suffix() const {
        return {};
    }
    // true when the bind (or the on-screen button) drives the module itself instead of switching it on and off;
    // bind_input then hears every press and release
    [[nodiscard]] virtual bool bind_activates() const {
        return false;
    }
    virtual void bind_input(bool) {
    }

protected:
    // a bind for a fresh profile; one the user set or cleared is kept
    void default_bind(int key);
    void default_enabled(bool enabled);

    virtual void on_enable() {
    }
    virtual void on_disable() {
    }

private:
    friend class setting::Base;
    friend class Manager;
    template <typename T>
    friend struct Registration;

    // identity without RTTI: Registration<T> stamps each feature with feature_type_tag<T>(), Manager::find matches on it
    void set_type_tag(const void* tag) {
        type_tag_ = tag;
    }
    [[nodiscard]] const void* type_tag() const {
        return type_tag_;
    }

    void add_setting(setting::Base& setting);

    std::string id_;
    std::string name_;
    std::string description_;
    Category category_;
    bool enabled_ = false;
    bool default_enabled_ = false;
    int bind_ = 0;
    int default_bind_ = 0;
    bool favorite_ = false;
    bool broken_ = false;
    const void* type_tag_ = nullptr;
    std::vector<setting::Base*> settings_;
};

}
