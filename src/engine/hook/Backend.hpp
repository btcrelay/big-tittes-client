#pragma once

#include <cstdint>
#include <memory>

namespace bigtittes::engine::hook {

// argument registers at a function entry: rcx/rdx/r8/r9 on windows x64, x0..x7 on arm64
class Registers {
public:
    explicit Registers(void* native) : native_(native) {
    }

    [[nodiscard]] std::uintptr_t arg(int index) const;
    void set_arg(int index, std::uintptr_t value);
    // the backend's own register context, for platform code that needs more than the arguments
    [[nodiscard]] void* native() const {
        return native_;
    }

private:
    void* native_;
};

using MidCallback = void (*)(Registers& registers);

// runs a callback before the instruction at `site`, then resumes the game
class Mid {
public:
    Mid();
    ~Mid();
    Mid(Mid&&) noexcept;
    Mid& operator=(Mid&&) noexcept;

    template <MidCallback Callback>
    bool attach(void* site) {
        return attach_raw(site, &thunk<Callback>);
    }

    void enable();
    void disable();
    void detach();
    [[nodiscard]] explicit operator bool() const;

private:
    template <MidCallback Callback>
    static void thunk(void* native) {
        Registers registers(native);
        Callback(registers);
    }

    bool attach_raw(void* site, void (*thunk)(void*));

    struct State;
    std::unique_ptr<State> state_;
};

// replaces the function at `site`; original() calls through to the game
class Detour {
public:
    Detour();
    ~Detour();
    Detour(Detour&&) noexcept;
    Detour& operator=(Detour&&) noexcept;

    bool attach(void* site, void* replacement);
    void enable();
    void disable();
    void detach();
    [[nodiscard]] explicit operator bool() const;
    [[nodiscard]] void* original() const;

    template <typename Result, typename... Args>
    Result call(Args... args) const {
        return reinterpret_cast<Result (*)(Args...)>(original())(args...);
    }

private:
    struct State;
    std::unique_ptr<State> state_;
};

}
