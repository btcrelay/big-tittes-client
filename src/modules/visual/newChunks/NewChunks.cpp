#include "modules/visual/newChunks/NewChunks.hpp"

#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/world/Block.hpp"
#include "modules/Manager.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/world/View.hpp"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>

namespace bigtittes::client::feature::impl::visual {

NewChunks::NewChunks() : Base("visual.new_chunks", "NewChunks", Category::visual) {
    describe("Highlights chunks nobody had loaded before you.");
    color_.describe("Color of the new chunk regions.");
    distance_.describe("How many chunks away new chunks are still drawn.");
}

void NewChunks::mark(int chunk_x, int chunk_z) {
    std::lock_guard lock(mutex_);
    chunks_.try_emplace(key(chunk_x, chunk_z));
}

void NewChunks::clear() {
    std::lock_guard lock(mutex_);
    chunks_.clear();
}

void NewChunks::settle(std::uintptr_t player) {
    // the whole column from the build limit down to the overworld floor: where the player happens to be (flying, in a
    // cave) never decides where the ground is
    constexpr int kTop = 319;
    constexpr int kBottom = -64;
    constexpr int kPerCall = 1;
    if (player == 0)
        return;
    engine::sdk::world::BlockReader reader(engine::sdk::LocalPlayer::from_address(player));
    std::lock_guard lock(mutex_);
    int done = 0;
    for (auto& [packed, chunk] : chunks_) {
        if (chunk.settled)
            continue;
        const int cx = static_cast<int>(static_cast<std::int32_t>(packed >> 32));
        const int cz = static_cast<int>(static_cast<std::int32_t>(packed & 0xFFFFFFFFU));
        // generated on the integrated server before the client has it: try again on a later frame
        if (reader.chunk_at(cx * 16 + 8, 0, cz * 16 + 8) == 0)
            continue;
        bool found_any = false;
        bool waiting = false;
        for (int i = 0; i < kSamples && !waiting; ++i) {
            for (int j = 0; j < kSamples; ++j) {
                const int x = std::min(cx * 16 + i * 4, cx * 16 + 15);
                const int z = std::min(cz * 16 + j * 4, cz * 16 + 15);
                float ground = std::numeric_limits<float>::quiet_NaN();
                for (int y = kTop; y >= kBottom; --y) {
                    const std::uintptr_t block = reader.block_at(x, y, z);
                    if (block == 0)
                        continue;
                    const std::string name = engine::sdk::world::bare_block_name(block);
                    // sub-chunks the server hasn't sent yet are filled with this placeholder; no ground is known there
                    if (name == "client_request_placeholder_block" || name == "unknown" ||
                        name.starts_with("info_update")) {
                        waiting = true;
                        break;
                    }
                    if (engine::sdk::world::is_solid(name)) {
                        ground = static_cast<float>(y + 1);
                        found_any = true;
                        break;
                    }
                }
                chunk.ground[i * kSamples + j] = ground;
            }
        }
        if (waiting || !found_any)
            continue;
        // a column with nothing solid (a hole to the void) borrows the chunk's lowest ground
        float lowest = std::numeric_limits<float>::max();
        for (const float value : chunk.ground) {
            if (!std::isnan(value))
                lowest = std::min(lowest, value);
        }
        for (float& value : chunk.ground) {
            if (std::isnan(value))
                value = lowest;
        }
        chunk.settled = true;
        if (++done >= kPerCall)
            break;
    }
}

void NewChunks::on_disable() {
    clear();
}

namespace {

// one quad with its own colour per corner; any corner the camera can't place drops the piece, which is why walls and
// floors are cut into small pieces first
void quad(ImDrawList* draw, const float (&points)[4][3], const ImU32 (&colors)[4]) {
    ImVec2 screen[4];
    for (int corner = 0; corner < 4; ++corner) {
        if (!rendering::world::project(points[corner], screen[corner]))
            return;
    }
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    draw->PrimReserve(6, 4);
    const auto base = static_cast<ImDrawIdx>(draw->_VtxCurrentIdx);
    for (int corner = 0; corner < 4; ++corner)
        draw->PrimWriteVtx(screen[corner], uv, colors[corner]);
    draw->PrimWriteIdx(base);
    draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1));
    draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
    draw->PrimWriteIdx(base);
    draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
    draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + 3));
}

ImU32 faded(const setting::Color::Value& color, float alpha) {
    return ImGui::ColorConvertFloat4ToU32({color[0], color[1], color[2], std::clamp(alpha, 0.0F, 1.0F)});
}

}

// neighbouring new chunks read as one region: a faint floor on the terrain, and a curtain rising from the ground along
// the region's outline that fades upwards and with distance. it stays where it is in the world
void NewChunks::render() {
    if (!is_enabled() || !rendering::world::ready() ||
        (!rendering::is_game_cursor_locked() && !rendering::is_menu_visible()))
        return;
    const auto player = engine::sdk::actor::local_player();
    engine::sdk::actor::View view;
    if (!engine::sdk::actor::read_view(engine::sdk::as_actor(player), view))
        return;
    constexpr float kWall = 3.0F;
    constexpr float kLift = 0.03F;
    constexpr int kPieces = kSamples - 1;
    constexpr float kStep = 16.0F / kPieces;
    const auto color = color_.value();
    const int center_x = static_cast<int>(std::floor(view.x)) >> 4;
    const int center_z = static_cast<int>(std::floor(view.z)) >> 4;
    const int limit = static_cast<int>(distance_.value());
    const float reach = static_cast<float>(limit * 16);
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    const auto fog = [&](float x, float z) {
        const float distance = std::hypot(x - static_cast<float>(view.x), z - static_cast<float>(view.z));
        return 1.0F - std::clamp(distance / reach, 0.0F, 1.0F);
    };
    const float edge_alpha = std::min(1.0F, color[3] * 3.0F);
    std::lock_guard lock(mutex_);
    for (const auto& [packed, chunk] : chunks_) {
        if (!chunk.settled)
            continue;
        const int cx = static_cast<int>(static_cast<std::int32_t>(packed >> 32));
        const int cz = static_cast<int>(static_cast<std::int32_t>(packed & 0xFFFFFFFFU));
        if (std::abs(cx - center_x) > limit || std::abs(cz - center_z) > limit)
            continue;
        const float x0 = static_cast<float>(cx * 16);
        const float z0 = static_cast<float>(cz * 16);
        const auto ground = [&](int i, int j) {
            return chunk.ground[i * kSamples + j] + kLift;
        };
        for (int i = 0; i < kPieces; ++i) {
            for (int j = 0; j < kPieces; ++j) {
                const float ax = x0 + i * kStep, az = z0 + j * kStep, bx = ax + kStep, bz = az + kStep;
                const float points[4][3]{{ax, ground(i, j), az},
                                         {bx, ground(i + 1, j), az},
                                         {bx, ground(i + 1, j + 1), bz},
                                         {ax, ground(i, j + 1), bz}};
                const ImU32 colors[4]{faded(color, color[3] * 0.5F * fog(ax, az)),
                                      faded(color, color[3] * 0.5F * fog(bx, az)),
                                      faded(color, color[3] * 0.5F * fog(bx, bz)),
                                      faded(color, color[3] * 0.5F * fog(ax, bz))};
                quad(draw, points, colors);
            }
        }
        // the sample indices along each side, walked in order; only sides facing a chunk outside the region
        const struct {
            int dx, dz;
            int i0, j0, di, dj;
        } sides[4]{{0, -1, 0, 0, 1, 0}, {1, 0, kPieces, 0, 0, 1}, {0, 1, kPieces, kPieces, -1, 0}, {-1, 0, 0, kPieces, 0, -1}};
        for (const auto& side : sides) {
            if (chunks_.contains(key(cx + side.dx, cz + side.dz)))
                continue;
            for (int piece = 0; piece < kPieces; ++piece) {
                const int i0 = side.i0 + side.di * piece, j0 = side.j0 + side.dj * piece;
                const int i1 = i0 + side.di, j1 = j0 + side.dj;
                const float p0[3]{x0 + i0 * kStep, ground(i0, j0), z0 + j0 * kStep};
                const float p1[3]{x0 + i1 * kStep, ground(i1, j1), z0 + j1 * kStep};
                const float f0 = fog(p0[0], p0[2]), f1 = fog(p1[0], p1[2]);
                const float points[4][3]{{p0[0], p0[1], p0[2]},
                                         {p1[0], p1[1], p1[2]},
                                         {p1[0], p1[1] + kWall, p1[2]},
                                         {p0[0], p0[1] + kWall, p0[2]}};
                const ImU32 colors[4]{faded(color, f0 * edge_alpha), faded(color, f1 * edge_alpha), faded(color, 0.0F),
                                      faded(color, 0.0F)};
                quad(draw, points, colors);
                ImVec2 a, b;
                if (rendering::world::project(p0, a) && rendering::world::project(p1, b))
                    draw->AddLine(a, b, faded(color, (f0 + f1) * 0.5F), 2.0F);
            }
        }
    }
}

const Registration<NewChunks> registration;

}
