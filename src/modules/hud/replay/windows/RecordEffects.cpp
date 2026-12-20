#include "modules/hud/replay/Recorder.hpp"

#include "engine/abi/String.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/incoming/Hold.hpp"
#include "engine/hook/windows/Fingerprints.hpp"
#include "engine/memory/Access.hpp"

#include <cmath>
#include <utility>

namespace bigtittes::replay {
namespace {

namespace incoming = engine::hook::impl::incoming;
namespace abi = engine::abi;
constexpr int kPlaySound = 0x56;
constexpr int kStopSound = 0x57;
constexpr int kSpawnParticle = 0x76;
constexpr int kActorEvent = 0x1B;
constexpr int kAnimateEntity = 0x9E;

// 26.70 and 26.71, from the packet serializers. Keep native units and identifiers in the clip.
struct PlaySoundLayout {
    static constexpr std::uintptr_t name = 0x30;
    static constexpr std::uintptr_t position = 0x50;
    static constexpr std::uintptr_t volume = 0x5C;
    static constexpr std::uintptr_t pitch = 0x60;
    static constexpr std::uintptr_t loop_count = 0x64;
};

struct StopSoundLayout {
    static constexpr std::uintptr_t name = 0x30;
    static constexpr std::uintptr_t all = 0x50;
    static constexpr std::uintptr_t music = 0x51;
};

struct ActorEventLayout {
    static constexpr std::uintptr_t runtime_id = 0x30;
    static constexpr std::uintptr_t event = 0x38;
    static constexpr std::uintptr_t data = 0x3C;
};

struct AnimationLayout {
    static constexpr std::uintptr_t runtime_ids = 0x30;
    static constexpr std::uintptr_t animation = 0x48;
    static constexpr std::uintptr_t next_state = 0x68;
    static constexpr std::uintptr_t stop_expression = 0x88;
    static constexpr std::uintptr_t controller = 0xB0;
    static constexpr std::uintptr_t blend_out = 0xD0;
};

struct ParticleLayout {
    static constexpr std::uintptr_t dimension = 0x30;
    static constexpr std::uintptr_t actor_unique_id = 0x38;
    static constexpr std::uintptr_t position = 0x40;
    static constexpr std::uintptr_t name = 0x50;
};

bool receive(int id, std::uintptr_t address) {
    if ((id != kPlaySound && id != kStopSound && id != kSpawnParticle && id != kActorEvent && id != kAnimateEntity) ||
        !is_recording_effects())
        return false;

    const auto read = [address](std::uintptr_t offset, auto& value) {
        return engine::memory::read(address + offset, &value, sizeof(value));
    };

    if (id == kActorEvent) {
        ActorEvent event;
        if (read(ActorEventLayout::runtime_id, event.runtime_id) && event.runtime_id &&
            read(ActorEventLayout::event, event.event) && read(ActorEventLayout::data, event.data)) {
            record_actor_event(event);
        }
    } else if (id == kAnimateEntity) {
        std::uintptr_t begin = 0;
        std::uintptr_t end = 0;
        if (!read(AnimationLayout::runtime_ids, begin) ||
            !read(AnimationLayout::runtime_ids + sizeof(begin), end) || !begin || end <= begin ||
            (end - begin) % sizeof(std::uint64_t) || (end - begin) / sizeof(std::uint64_t) > kMaxAnimationTargets) {
            return false;
        }
        AnimationEvent event;
        event.animation = abi::read_string(address + AnimationLayout::animation, kMaxResourceName);
        if (event.animation.empty() || !read(AnimationLayout::blend_out, event.blend_out) ||
            !std::isfinite(event.blend_out)) {
            return false;
        }
        event.runtime_ids.resize((end - begin) / sizeof(std::uint64_t));
        if (!engine::memory::read(begin, event.runtime_ids.data(), end - begin))
            return false;
        event.next_state = abi::read_string(address + AnimationLayout::next_state, kMaxResourceName);
        event.stop_expression = abi::read_string(address + AnimationLayout::stop_expression, kMaxAnimationExpression);
        event.controller = abi::read_string(address + AnimationLayout::controller, kMaxResourceName);
        record_animation(std::move(event));
    } else if (id == kSpawnParticle) {
        ParticleEvent event;
        event.name = abi::read_string(address + ParticleLayout::name, kMaxResourceName);
        if (!event.name.empty() && read(ParticleLayout::position, event.position) &&
            read(ParticleLayout::actor_unique_id, event.actor_unique_id) &&
            read(ParticleLayout::dimension, event.dimension) && event.position.is_finite() &&
            std::abs(event.position.x) <= 32000000 && std::abs(event.position.z) <= 32000000 &&
            std::abs(event.position.y) <= 8192) {
            record_particle(std::move(event));
        }
    } else if (id == kPlaySound) {
        SoundEvent event;
        event.name = abi::read_string(address + PlaySoundLayout::name, kMaxResourceName);
        if (!event.name.empty() && read(PlaySoundLayout::position, event.packet_position) &&
            read(PlaySoundLayout::volume, event.volume) && read(PlaySoundLayout::pitch, event.pitch) &&
            read(PlaySoundLayout::loop_count, event.loop_count) &&
            std::isfinite(event.volume) && std::isfinite(event.pitch)) {
            record_sound(std::move(event));
        }
    } else {
        SoundEvent event;
        event.action = SoundAction::stop;
        event.name = abi::read_string(address + StopSoundLayout::name, kMaxResourceName);
        std::uint8_t all = 0;
        std::uint8_t music = 0;
        if (read(StopSoundLayout::all, all) && read(StopSoundLayout::music, music) && all <= 1 && music <= 1 &&
            (!event.name.empty() || all || music)) {
            event.stop_all = all != 0;
            event.stop_music = music != 0;
            record_sound(std::move(event));
        }
    }
    return false;
}

void install() {
    constexpr auto build = engine::hook::windows::game_build;
    if constexpr (build == "1.26.70.3" || build == "1.26.71.1")
        incoming::add_policy(&receive);
}

const engine::hook::Registration registration{install};

}
}
