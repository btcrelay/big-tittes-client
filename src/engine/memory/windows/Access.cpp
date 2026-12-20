#include "engine/memory/Access.hpp"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstring>

// a byte copy with no stack frame; a fault inside it is turned into "return 0" by the handler below.
// ReadProcessMemory did the same job but under wine every call is a round trip to the wine server, and the client
// reads game memory a few hundred times a frame
extern "C" int bigtittes_safe_copy(void* destination, const void* source, std::size_t size);
extern "C" char bigtittes_safe_copy_end;

asm(R"(
    .text
    .globl bigtittes_safe_copy
bigtittes_safe_copy:
    test %r8, %r8
    jz 2f
1:
    movb (%rdx), %al
    movb %al, (%rcx)
    inc %rdx
    inc %rcx
    dec %r8
    jnz 1b
2:
    mov $1, %eax
    ret
    .globl bigtittes_safe_copy_end
bigtittes_safe_copy_end:
    nop
)");

namespace bigtittes::engine::memory {
namespace {

LONG CALLBACK on_fault(EXCEPTION_POINTERS* info) {
    const auto code = info->ExceptionRecord->ExceptionCode;
    CONTEXT* context = info->ContextRecord;
    const auto start = reinterpret_cast<DWORD64>(&bigtittes_safe_copy);
    const auto end = reinterpret_cast<DWORD64>(&bigtittes_safe_copy_end);
    // a guard page (another thread's stack edge) faults with its own code; the guard is spent either way
    if ((code != EXCEPTION_ACCESS_VIOLATION && code != STATUS_GUARD_PAGE_VIOLATION) || context->Rip < start ||
        context->Rip >= end) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    // the copy never touches the stack, so rsp still points at its return address
    context->Rax = 0;
    context->Rip = *reinterpret_cast<DWORD64*>(context->Rsp);
    context->Rsp += 8;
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

bool read(std::uintptr_t address, void* out, std::size_t size) {
    if (address < 0x10000 || guard.handler == nullptr) {
        SIZE_T done = 0;
        return address != 0 &&
            ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(address), out, size, &done) &&
            done == size;
    }
    return bigtittes_safe_copy(out, reinterpret_cast<const void*>(address), size) != 0;
}

bool write(std::uintptr_t address, const void* in, std::size_t size) {
    if (address >= 0x10000 && guard.handler != nullptr &&
        bigtittes_safe_copy(reinterpret_cast<void*>(address), in, size) != 0) {
        return true;
    }
    // read-only targets still go through the slow path, which can write past page protection
    SIZE_T done = 0;
    return address != 0 &&
        WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<LPVOID>(address), in, size, &done) && done == size;
}

bool in_image(std::uintptr_t address) {
    static const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    static const auto size = [] {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        return static_cast<std::uintptr_t>(nt->OptionalHeader.SizeOfImage);
    }();
    return address >= base && address < base + size;
}

bool write_code(std::uintptr_t address, const void* in, std::size_t size) {
    auto* target = reinterpret_cast<void*>(address);
    DWORD old = 0;
    if (address == 0 || in == nullptr || size == 0 || !VirtualProtect(target, size, PAGE_EXECUTE_READWRITE, &old)) {
        return false;
    }
    std::memcpy(target, in, size);
    VirtualProtect(target, size, old, &old);
    FlushInstructionCache(GetCurrentProcess(), target, size);
    return true;
}

}
