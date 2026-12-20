#include "modules/visual/jumpCircles/JumpCircles.hpp"

#include "modules/Manager.hpp"
#include "modules/visual/jumpCircles/Occlusion.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/world/View.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace bigtittes::client::feature::impl::visual {

JumpCircles::JumpCircles() : Base("visual.jumpcircles", "Jump Circles", Category::visual) {
    describe("Expanding jump shockwaves that climb nearby block surfaces.");
    mode_.describe("Sonar: a bright expanding rim with a soft glowing halo.");
    color_.describe("Wave color and opacity. The center of the ring stays transparent.");
    radius_.describe("Maximum distance reached by each shockwave.");
    duration_.describe("How long each wave expands and fades.");
}

JumpCircles::~JumpCircles() {
    on_unload();
}

void JumpCircles::on_unload() {
    {
        std::lock_guard lock(mutex_);
        stopping_ = true;
        jobs_.clear();
    }
    jobs_ready_.notify_all();
    if (worker_.joinable())
        worker_.join();
}

void JumpCircles::on_disable() {
    std::lock_guard lock(mutex_);
    pulses_.clear();
    jobs_.clear();
    world_ = 0;
}

void JumpCircles::set_world(std::uintptr_t world) {
    std::lock_guard lock(mutex_);
    if (world_ != world) {
        pulses_.clear();
        jobs_.clear();
    }
    world_ = world;
}

void JumpCircles::spawn(const Point& center, std::shared_ptr<const std::vector<Surface>> surfaces) {
    if (surfaces == nullptr || surfaces->empty())
        return;
    {
        std::lock_guard lock(mutex_);
        if (stopping_)
            return;
        // a backlog means jumps outpace the worker; the oldest wave would be half over by the time it showed
        if (jobs_.size() >= 4)
            jobs_.pop_front();
        jobs_.push_back({center, Clock::now(), radius(), static_cast<float>(duration_.value()), world_, std::move(surfaces)});
        if (!worker_.joinable())
            worker_ = std::thread([this] {
                work();
            });
    }
    jobs_ready_.notify_one();
}

void JumpCircles::work() {
    while (true) {
        Job job;
        {
            std::unique_lock lock(mutex_);
            jobs_ready_.wait(lock, [this] {
                return stopping_ || !jobs_.empty();
            });
            if (stopping_)
                return;
            job = std::move(jobs_.front());
            jobs_.pop_front();
        }
        auto propagation = std::make_shared<engine::logic::jump_circles::Propagation>(*job.surfaces, job.center);
        std::lock_guard lock(mutex_);
        if (stopping_ || job.world != world_)
            continue;
        const auto now = Clock::now();
        std::erase_if(pulses_, [&](const Pulse& pulse) {
            return std::chrono::duration<float>(now - pulse.born).count() >= pulse.duration;
        });
        // Never sacrifice an unexpired ring to make room for the next jump.
        if (pulses_.size() >= 32)
            continue;
        pulses_.push_back({job.center, job.born, job.radius, job.duration, std::move(job.surfaces), std::move(propagation)});
    }
}

void JumpCircles::render() {
    std::unique_lock lock(mutex_);
    const auto now = Clock::now();
    std::erase_if(pulses_, [&](const Pulse& pulse) {
        return std::chrono::duration<float>(now - pulse.born).count() >= pulse.duration;
    });
    if (pulses_.empty())
        return;
    // The snapshots share immutable terrain and propagation data with the worker.
    const auto pulses = pulses_;
    lock.unlock();
    if (!rendering::world::ready()) {
        return;
    }
    if (!rendering::is_game_cursor_locked())
        return;
    float camera[3]{};
    if (!rendering::world::ahead(0.0F, camera))
        return;
    const auto& color = color_.value();
    auto* draw = ImGui::GetBackgroundDrawList();
    const auto white_uv = ImGui::GetFontTexUvWhitePixel();
    std::vector<engine::logic::jump_circles::Triangle> triangles, visible_triangles;
    triangles.reserve(8192);
    for (const Pulse& pulse : pulses) {
        engine::logic::jump_circles::Occlusion occlusion({camera[0], camera[1], camera[2]});
        occlusion.add(*pulse.surfaces);
        const float progress = std::chrono::duration<float>(now - pulse.born).count() / pulse.duration;
        const float radius = pulse.radius * progress;
        const float fade_time = std::clamp((progress - 0.45F) / 0.55F, 0.0F, 1.0F);
        const float fade = 1.0F - fade_time * fade_time * (3.0F - 2.0F * fade_time);
        visible_triangles.clear();
        for (std::size_t index = 0; index < pulse.surfaces->size(); ++index) {
            const Surface& surface = (*pulse.surfaces)[index];
            if (surface.axis == 1 && surface.normal < 0)
                continue;
            if ((camera[surface.axis] - surface.plane) * surface.normal <= 0.0F)
                continue;
            triangles.clear();
            pulse.propagation->append(index, radius, 0.26F, triangles);
            for (auto& triangle : triangles)
                for (auto& vertex : triangle)
                    vertex.point[surface.axis] += surface.normal * 0.012F;
            if (triangles.empty())
                continue;
            occlusion.select(surface);
            for (const auto& triangle : triangles)
                occlusion.append_visible(triangle, visible_triangles);
        }
        for (const auto& triangle : visible_triangles) {
            ImVec2 screen[3];
            bool visible = true;
            for (int i = 0; i < 3; ++i)
                visible &= rendering::world::project(triangle[i].point.data(), screen[i]);
            if (!visible)
                continue;
            const float area = (screen[1].x - screen[0].x) * (screen[2].y - screen[0].y) -
                (screen[1].y - screen[0].y) * (screen[2].x - screen[0].x);
            if (std::abs(area) < 0.001F)
                continue;
            draw->PrimReserve(3, 3);
            const auto base = static_cast<ImDrawIdx>(draw->_VtxCurrentIdx);
            for (int i = 0; i < 3; ++i)
                draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + i));
            for (int i = 0; i < 3; ++i) {
                const float intensity = triangle[i].intensity;
                const float highlight = 0.35F * intensity * intensity;
                const ImU32 tint = ImGui::ColorConvertFloat4ToU32(
                    {color[0] + (1.0F - color[0]) * highlight, color[1] + (1.0F - color[1]) * highlight,
                     color[2] + (1.0F - color[2]) * highlight, color[3] * fade * intensity});
                draw->PrimWriteVtx(screen[i], white_uv, tint);
            }
        }
    }
}

const Registration<JumpCircles> registration;

}
