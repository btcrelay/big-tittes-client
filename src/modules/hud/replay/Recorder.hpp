#pragma once

#include "modules/hud/replay/Clip.hpp"

#include <optional>

namespace bigtittes::replay {

struct RecordStatus {
    bool enabled = false;
    bool active_world = false;
    Time length = 0;
    std::size_t tiles = 0;
};

struct CaptureStamp {
    std::uint64_t session = 0;
    Time time = 0;
};

void set_recording(bool enabled);
void set_record_length(Time length);
[[nodiscard]] RecordStatus recording_status();
[[nodiscard]] std::optional<Clip> capture_recent();
void mark_moment();

[[nodiscard]] bool is_recording_effects();
[[nodiscard]] std::optional<CaptureStamp> footage_stamp();
void record_footage(CaptureStamp stamp, FootageFrame frame);
void record_sound(SoundEvent event);
void record_particle(ParticleEvent event);
void record_actor_event(ActorEvent event);
void record_animation(AnimationEvent event);

}
