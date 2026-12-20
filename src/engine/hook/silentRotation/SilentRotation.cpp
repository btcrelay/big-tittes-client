#include "engine/hook/silentRotation/SilentRotation.hpp"

#include "engine/hook/Manager.hpp"

#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <cmath>
#include <cstdint>
#include <mutex>

namespace bigtittes::engine::hook::impl::silent_rotation {
namespace {

constexpr float kRadians = logic::kDegreesPerRadian;
constexpr std::uintptr_t kMoveFields[]{auth_input::move, auth_input::raw_move, auth_input::analog_move};

struct Silent {
    const void* owner = nullptr;
    float yaw = 0.0F;
    float pitch = 0.0F;
    bool correct_movement = false;
};

std::mutex silent_mutex;
Silent silent;
bool sent_known = false;
float sent_yaw = 0.0F;
float sent_pitch = 0.0F;

// Proper movement correction: the keys keep walking where the real view points while the server sees the silent
// yaw. the server rebuilds the walk from the packet like the client does (computeLeaf): a non-zero analog stick wins
// over the key bits, so the turned walk goes out as the stick and the key bits stay as pressed. turned exactly
// instead of snapped to keys, the client predicts the unturned walk and any snapping leaves the two disagreeing.
// the move vectors are {x, forward} with x positive to the left, so a walk heads towards yaw - atan2(x, forward)
void correct_movement(std::uintptr_t packet, float real_yaw, float silent_yaw) {
    float vector[2]{};
    if (!sdk::entity::read_floats(packet + auth_input::move, vector, 2)) {
        return;
    }
    const float length = std::hypot(vector[0], vector[1]);
    if (length < 1.0e-4F) {
        return;
    }
    const float angle = std::atan2(vector[0], vector[1]) + logic::wrap_degrees(silent_yaw - real_yaw) / kRadians;
    const float turned[2]{length * std::sin(angle), length * std::cos(angle)};
    for (const std::uintptr_t field : kMoveFields) {
        sdk::entity::write_bytes(packet + field, turned, sizeof(turned));
    }
}

// what the client had in the packet before the server's copy was edited
struct Original {
    std::uintptr_t packet = 0;
    float rotation[2]{};
    float head = 0.0F;
    float move[3][2]{};
};
thread_local Original original;

void on_write(std::uintptr_t packet) {
    original.packet = 0;
    Silent now;
    {
        std::lock_guard lock(silent_mutex);
        now = silent;
    }
    if (packet == 0) {
        return;
    }
    if (now.owner == nullptr) {
        float real[2]{};
        if (sdk::entity::read_floats(packet + auth_input::rotation, real, 2)) {
            std::lock_guard lock(silent_mutex);
            sent_known = true;
            sent_pitch = real[0];
            sent_yaw = real[1];
        }
        return;
    }
    original.packet = packet;
    (void)sdk::entity::read_floats(packet + auth_input::rotation, original.rotation, 2);
    (void)sdk::entity::read_floats(packet + auth_input::head_yaw, &original.head, 1);
    for (int field = 0; field < 3; ++field) {
        (void)sdk::entity::read_floats(packet + kMoveFields[field], original.move[field], 2);
    }
    float real[2]{};
    const bool have_real = sdk::entity::read_floats(packet + auth_input::rotation, real, 2);
    // the silent yaw piles up turns, send it next to the real one so the server never sees a jump of a full turn
    const float yaw = have_real ? real[1] + logic::wrap_degrees(now.yaw - real[1]) : now.yaw;
    const float rotation[2]{now.pitch, yaw};
    sdk::entity::write_bytes(packet + auth_input::rotation, rotation, sizeof(rotation));
    sdk::entity::write_bytes(packet + auth_input::head_yaw, &yaw, sizeof(yaw));
    {
        std::lock_guard lock(silent_mutex);
        sent_known = true;
        sent_pitch = now.pitch;
        sent_yaw = yaw;
    }
    if (now.correct_movement && have_real) {
        correct_movement(packet, real[1], yaw);
    }
}

// the client keeps the packet to replay its input after a correction; with the silent values left in, a replay
// would turn the real view and walk the corrected keys
void on_written(std::uintptr_t packet) {
    if (packet == 0 || original.packet != packet) {
        return;
    }
    original.packet = 0;
    sdk::entity::write_bytes(packet + auth_input::rotation, original.rotation, sizeof(original.rotation));
    sdk::entity::write_bytes(packet + auth_input::head_yaw, &original.head, sizeof(original.head));
    for (int field = 0; field < 3; ++field) {
        sdk::entity::write_bytes(packet + kMoveFields[field], original.move[field], sizeof(original.move[field]));
    }
}

void install() {
    auth_input::listen_write(&on_write);
    auth_input::listen_written(&on_written);
}

void remove() {
    std::lock_guard lock(silent_mutex);
    silent = {};
    sent_known = false;
}

}

bool set(const void* owner, float yaw, float pitch, bool correct_movement) {
    std::lock_guard lock(silent_mutex);
    if (silent.owner != nullptr && silent.owner != owner) {
        return false;
    }
    silent = {owner, yaw, pitch, correct_movement};
    return true;
}

void release(const void* owner) {
    std::lock_guard lock(silent_mutex);
    if (silent.owner == owner) {
        silent = {};
    }
}

bool last_sent(float& yaw, float& pitch) {
    std::lock_guard lock(silent_mutex);
    yaw = sent_yaw;
    pitch = sent_pitch;
    return sent_known;
}

bool held_by_other(const void* owner) {
    std::lock_guard lock(silent_mutex);
    return silent.owner != nullptr && silent.owner != owner;
}

const Registration registration{install, nullptr, remove};

}
