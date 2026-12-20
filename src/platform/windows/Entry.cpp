#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "client/Client.hpp"
#include "modules/Manager.hpp"
#include "engine/hook/windows/GameImage.hpp"
#include "engine/memory/Image.hpp"
#include "platform/Log.hpp"

namespace {

using bigtittes::client::feature::Base;

// past this many modules off, the build is too far from the one the offsets came from to be worth running
constexpr std::size_t kMaxBrokenModules = 15;

HMODULE self = nullptr;
HANDLE unload_requested = nullptr;

std::wstring widen(const std::string& text) {
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), length);
    return out;
}

void tell(const std::string& text) {
    MessageBoxW(nullptr, widen(text).c_str(), L"BigTittes", MB_OK | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND);
}

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

Base* module_named(std::string_view user) {
    const std::string wanted = lower(user);
    const bool legacy = wanted.find('.') == std::string::npos;
    for (const auto& feature : bigtittes::client::feature::Manager::instance().features()) {
        const std::string_view id = feature->id();
        if (id == wanted || (legacy && lower(id.substr(id.rfind('.') + 1)) == wanted)) {
            return feature.get();
        }
    }
    return nullptr;
}

struct Verdict {
    std::set<Base*> broken;
    // a changed site in shared code or a hook every module leans on: no telling what still works
    bool core = false;
};

Verdict judge(const bigtittes::engine::hook::windows::GameCheck& check) {
    Verdict verdict;
    for (const auto& site : check.mismatched) {
        bigtittes::platform::log::write("entry", std::string("hook site differs: ") + site.name);
        std::string_view users = site.users;
        while (!users.empty()) {
            const std::size_t comma = users.find(',');
            const std::string_view user = users.substr(0, comma);
            users = comma == std::string_view::npos ? std::string_view() : users.substr(comma + 1);
            if (Base* feature = user == "core" ? nullptr : module_named(user)) {
                verdict.broken.insert(feature);
            } else {
                verdict.core = true;
            }
        }
    }
    return verdict;
}

std::string version_line(const bigtittes::engine::hook::windows::GameCheck& check) {
    return check.build == check.expected
        ? std::string()
        : "This Minecraft is " + (check.build.empty() ? std::string("an unknown version") : check.build) +
            ", BigTittes is made for " + check.expected + ".\n\n";
}

// nothing in the game has been touched yet: say why, put the overlay back and leave
void finish() {
    bigtittes::client::shutdown();
    CloseHandle(unload_requested);
    unload_requested = nullptr;
    FreeLibraryAndExitThread(self, 0);
}

void refuse(const std::string& reason) {
    bigtittes::platform::log::write("entry", "refused: " + reason);
    tell(reason + "\n\nNothing was changed and BigTittes unloaded itself.");
    finish();
}

DWORD WINAPI load_bigtittes(LPVOID) {
    // the modules exist before anything in the game is hooked, so the check can name the ones a changed site breaks
    bigtittes::client::init(false);
    const auto check = bigtittes::engine::hook::windows::check_game();
    const Verdict verdict = judge(check);
    if (verdict.core) {
        refuse(version_line(check) + "Hooks every module relies on don't match this build.");
        return 0;
    }
    if (verdict.broken.size() > kMaxBrokenModules) {
        refuse(version_line(check) + std::to_string(verdict.broken.size()) + " modules wouldn't work on it.");
        return 0;
    }
    for (const auto& site : check.mismatched) {
        bigtittes::engine::memory::distrust(site.offset, 32);
    }
    std::vector<std::string> names;
    for (Base* feature : verdict.broken) {
        feature->mark_broken();
        names.emplace_back(feature->name());
    }
    bigtittes::client::init_hooks();
    bigtittes::platform::log::write("entry",
                                   "Minecraft " + check.build + ": " + std::to_string(check.sites) + " hook sites, " +
                                       std::to_string(check.mismatched.size()) + " differ");
    if (!names.empty()) {
        std::sort(names.begin(), names.end());
        std::string list;
        for (const std::string& name : names) {
            list += "\n  - " + name;
        }
        tell(version_line(check) + "These modules don't match this Minecraft and are turned off:" + list);
    }
    if (bigtittes::client::is_initialized()) {
        bigtittes::platform::log::write("entry", "low bigtittes, high offsets");
    }

    WaitForSingleObject(unload_requested, INFINITE);
    bigtittes::platform::log::write("entry", "unload: shutdown start");
    finish();
    bigtittes::platform::log::write("entry", "unload: shutdown done");
    return 0;
}

}

extern "C" __declspec(dllexport) DWORD WINAPI bigtittes_unload(LPVOID) {
    return unload_requested != nullptr && SetEvent(unload_requested) ? 1 : 0;
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        self = module;
        DisableThreadLibraryCalls(module);
        unload_requested = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (unload_requested == nullptr) {
            return FALSE;
        }
        if (HANDLE thread = CreateThread(nullptr, 0, load_bigtittes, nullptr, 0, nullptr)) {
            CloseHandle(thread);
        } else {
            CloseHandle(unload_requested);
            unload_requested = nullptr;
            return FALSE;
        }
    }
    return TRUE;
}
