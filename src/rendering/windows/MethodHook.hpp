#pragma once

#include <safetyhook.hpp>

#include <atomic>
#include <cstddef>

namespace bigtittes::rendering {

class MethodHook {
public:
    MethodHook() = default;
    ~MethodHook();
    MethodHook(const MethodHook&) = delete;
    MethodHook& operator=(const MethodHook&) = delete;

    bool attach(void* object, std::size_t index, void* replacement);
    void reset();
    [[nodiscard]] explicit operator bool() const;

    template <typename Result, typename... Args>
    Result call(Args... args) {
        if (void* original = native_original_.load(std::memory_order_acquire)) {
            return reinterpret_cast<Result (*)(Args...)>(original)(args...);
        }
        return inline_hook_.call<Result>(args...);
    }

private:
    safetyhook::InlineHook inline_hook_;
    void** native_slot_ = nullptr;
    std::atomic<void*> native_original_ = nullptr;
    void* replacement_ = nullptr;
    bool installed_ = false;
};

}
