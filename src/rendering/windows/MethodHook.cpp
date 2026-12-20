#include "rendering/windows/MethodHook.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <utility>

// A native D3DMetal vtable can be writable even though Wine reports MEM_FREE. Keep the
// pointer exchange atomic, and contain a read-only-table fault at this one instruction.
extern "C" void* bigtittes_exchange_method(void** slot, void* replacement, void* expected);
extern "C" char bigtittes_exchange_method_end;

asm(R"(
    .text
    .globl bigtittes_exchange_method
bigtittes_exchange_method:
    mov %r8, %rax
    lock cmpxchg %rdx, (%rcx)
    ret
    .globl bigtittes_exchange_method_end
bigtittes_exchange_method_end:
    nop
)");

namespace bigtittes::rendering {
namespace {

LONG CALLBACK on_fault(EXCEPTION_POINTERS* info) {
    const auto start = reinterpret_cast<DWORD64>(&bigtittes_exchange_method);
    const auto end = reinterpret_cast<DWORD64>(&bigtittes_exchange_method_end);
    auto* context = info->ContextRecord;
    if (info->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || context->Rip < start ||
        context->Rip >= end) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    context->Rax = 0;
    context->Rip = *reinterpret_cast<DWORD64*>(context->Rsp);
    context->Rsp += sizeof(DWORD64);
    return EXCEPTION_CONTINUE_EXECUTION;
}

struct Guard {
    PVOID handler = AddVectoredExceptionHandler(1, &on_fault);
    ~Guard() {
        if (handler != nullptr) {
            RemoveVectoredExceptionHandler(handler);
        }
    }
};

const Guard guard;

}

MethodHook::~MethodHook() {
    reset();
}

bool MethodHook::attach(void* object, std::size_t index, void* replacement) {
    if (installed_) {
        return true;
    }
    if (object == nullptr || replacement == nullptr) {
        return false;
    }
    auto** slot = *static_cast<void***>(object) + index;
    void* target = *slot;
    MEMORY_BASIC_INFORMATION memory{};
    if (VirtualQuery(target, &memory, sizeof(memory)) == 0) {
        return false;
    }
    if (memory.State == MEM_COMMIT) {
        auto hook = safetyhook::InlineHook::create(target, replacement, safetyhook::InlineHook::StartDisabled);
        if (!hook) {
            return false;
        }
        inline_hook_ = std::move(*hook);
        native_slot_ = nullptr;
        native_original_.store(nullptr, std::memory_order_release);
        installed_ = inline_hook_.enable().has_value();
        return installed_;
    }
    if (memory.State != MEM_FREE || guard.handler == nullptr ||
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") == nullptr) {
        return false;
    }
    native_slot_ = slot;
    native_original_.store(target, std::memory_order_release);
    replacement_ = replacement;
    installed_ = bigtittes_exchange_method(slot, replacement, target) == target;
    return installed_;
}

void MethodHook::reset() {
    if (!installed_) {
        return;
    }
    if (native_slot_ != nullptr) {
        if (bigtittes_exchange_method(native_slot_, native_original_.load(std::memory_order_acquire), replacement_) !=
            replacement_) {
            return;
        }
    } else if (!inline_hook_.disable()) {
        return;
    }
    installed_ = false;
}

MethodHook::operator bool() const {
    return installed_;
}

}
