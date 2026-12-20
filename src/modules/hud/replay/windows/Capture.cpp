#include "modules/hud/replay/windows/Capture.hpp"

#include "modules/hud/replay/Footage.hpp"
#include "modules/hud/replay/Recorder.hpp"

#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

namespace bigtittes::replay::capture {

using Microsoft::WRL::ComPtr;

struct ReadbackBuffer {
    ComPtr<ID3D12Resource> resource;
    UINT64 capacity;
};

struct Readback {
    std::shared_ptr<ReadbackBuffer> buffer;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 second_offset = 0;
    UINT64 fence = 0;
    UINT width = 0;
    UINT height = 0;
    bool bgra = false;
    bool has_modules = false;
    CaptureStamp stamp;
};

namespace {

std::optional<FootageFrame> encode(Readback& frame);

class Encoder {
public:
    ~Encoder() { stop(); }

    bool ready() {
        std::lock_guard lock(mutex_);
        return !stopping_ && next_job_ - next_result_ < finished_.size();
    }

    void push(const Readback& frame) {
        std::lock_guard lock(mutex_);
        if (stopping_ || next_job_ - next_result_ >= finished_.size())
            return;
        try {
            for (auto& worker : workers_) {
                if (!worker.joinable())
                    worker = std::thread([this] { run(); });
            }
            pending_.push_back({next_job_, frame});
            ++next_job_;
            wake_.notify_one();
        } catch (const std::exception&) {
            // Capture load must stay optional even when the game is low on resources.
        }
    }

    void stop() {
        {
            std::lock_guard lock(mutex_);
            stopping_ = true;
            pending_.clear();
        }
        wake_.notify_all();
        for (auto& worker : workers_) {
            if (worker.joinable())
                worker.join();
        }
        std::lock_guard lock(mutex_);
        next_job_ = 0;
        next_result_ = 0;
        publishing_ = false;
        finished_ = {};
        stopping_ = false;
    }

private:
    struct Job {
        std::size_t id;
        Readback frame;
    };
    struct Result {
        CaptureStamp stamp;
        std::optional<FootageFrame> footage;
    };

    void run() {
        for (;;) {
            Job job{};
            {
                std::unique_lock lock(mutex_);
                wake_.wait(lock, [this] { return stopping_ || !pending_.empty(); });
                if (stopping_)
                    return;
                job = std::move(pending_.front());
                pending_.pop_front();
            }

            std::optional<FootageFrame> footage;
            try {
                footage = encode(job.frame);
            } catch (const std::exception&) {
            }

            std::unique_lock lock(mutex_);
            if (stopping_)
                return;
            finished_[job.id % finished_.size()] = Result{job.frame.stamp, std::move(footage)};
            if (publishing_)
                continue;
            publishing_ = true;
            while (!stopping_) {
                auto& slot = finished_[next_result_ % finished_.size()];
                if (!slot)
                    break;
                auto result = std::move(*slot);
                slot.reset();
                ++next_result_;
                // Preserve capture order without holding up Present while the recorder snapshots a clip.
                lock.unlock();
                try {
                    if (result.footage)
                        record_footage(result.stamp, std::move(*result.footage));
                } catch (const std::exception&) {
                }
                lock.lock();
            }
            publishing_ = false;
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> pending_;
    std::array<std::optional<Result>, 6> finished_;
    std::size_t next_job_ = 0;
    std::size_t next_result_ = 0;
    bool stopping_ = false;
    bool publishing_ = false;
    std::array<std::thread, 3> workers_;
};

std::array<Readback, 4> readbacks;
std::optional<CaptureStamp> last;
double next_sample = 0;
Encoder encoder;

bool rgba_format(DXGI_FORMAT format, bool& bgra) {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        bgra = false;
        return true;
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        bgra = true;
        return true;
    default:
        return false;
    }
}

bool allocate(Readback& frame, ID3D12Device* device, const D3D12_RESOURCE_DESC& texture, bool has_modules) {
    UINT64 footprint_bytes = 0;
    device->GetCopyableFootprints(&texture, 0, 1, 0, &frame.layout, nullptr, nullptr, &footprint_bytes);
    if (!footprint_bytes || footprint_bytes == UINT64_MAX)
        return false;
    constexpr UINT64 alignment = D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT;
    frame.second_offset = (footprint_bytes + alignment - 1) & ~(alignment - 1);
    const UINT64 needed = frame.second_offset + (has_modules ? footprint_bytes : 0);
    if (frame.buffer && frame.buffer->capacity >= needed)
        return true;

    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = needed;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> resource;
    if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST,
                                               nullptr, IID_PPV_ARGS(&resource))))
        return false;
    try {
        frame.buffer = std::make_shared<ReadbackBuffer>(ReadbackBuffer{std::move(resource), needed});
    } catch (const std::exception&) {
        return false;
    }
    return true;
}

Image sample(const Readback& frame, const std::uint8_t* pixels) {
    const double scale = std::min({1.0, static_cast<double>(kFootageWidth) / frame.width,
                                  static_cast<double>(kFootageHeight) / frame.height});
    const auto width = std::clamp(static_cast<int>(frame.width * scale), 1, kFootageWidth);
    const auto height = std::clamp(static_cast<int>(frame.height * scale), 1, kFootageHeight);
    return resample_footage(pixels, static_cast<int>(frame.width), static_cast<int>(frame.height),
                            frame.layout.Footprint.RowPitch, frame.bgra, width, height);
}

std::optional<FootageFrame> encode(Readback& frame) {
    auto* resource = frame.buffer->resource.Get();
    const D3D12_RANGE read{0, static_cast<SIZE_T>(frame.buffer->capacity)};
    void* mapped = nullptr;
    if (FAILED(resource->Map(0, &read, &mapped)) || !mapped)
        return std::nullopt;

    Image game, modules;
    const auto* pixels = static_cast<const std::uint8_t*>(mapped);
    const D3D12_RANGE no_write{0, 0};
    try {
        game = sample(frame, pixels);
        if (frame.has_modules)
            modules = sample(frame, pixels + frame.second_offset);
    } catch (const std::exception&) {
        resource->Unmap(0, &no_write);
        return std::nullopt;
    }
    resource->Unmap(0, &no_write);
    frame.buffer.reset();

    FootageFrame footage;
    if (!encode_footage(game, footage.game))
        return std::nullopt;
    if (!modules.pixels.empty() && modules.pixels != game.pixels && !encode_footage(modules, footage.with_modules))
        footage.with_modules.clear();
    return footage;
}

}

Readback* begin(ID3D12Device* device, ID3D12Resource* buffer, bool has_modules) {
    const auto stamp = footage_stamp();
    if (!stamp ||
        (last && last->session == stamp->session && (stamp->time <= last->time || stamp->time + 1 < next_sample)) ||
        !encoder.ready()) {
        return nullptr;
    }
    const auto texture = buffer->GetDesc();
    bool bgra = false;
    if (texture.SampleDesc.Count != 1 || texture.Width == 0 || texture.Height == 0 || texture.Width > 4096 ||
        texture.Height > 4096 || texture.Width * texture.Height > 9000000 || !rgba_format(texture.Format, bgra))
        return nullptr;

    for (auto& frame : readbacks) {
        if (frame.fence || (frame.buffer && !frame.buffer.unique()) ||
            !allocate(frame, device, texture, has_modules))
            continue;
        frame.width = static_cast<UINT>(texture.Width);
        frame.height = texture.Height;
        frame.bgra = bgra;
        frame.has_modules = has_modules;
        frame.stamp = *stamp;
        return &frame;
    }
    return nullptr;
}

void copy(Readback* frame, ID3D12GraphicsCommandList* commands, ID3D12Resource* buffer,
          D3D12_RESOURCE_STATES state, bool with_modules) {
    if (!frame || (with_modules && !frame->has_modules))
        return;
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {buffer, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, state, D3D12_RESOURCE_STATE_COPY_SOURCE};
    commands->ResourceBarrier(1, &barrier);
    D3D12_TEXTURE_COPY_LOCATION source{};
    source.pResource = buffer;
    source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    D3D12_TEXTURE_COPY_LOCATION target{};
    target.pResource = frame->buffer->resource.Get();
    target.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    target.PlacedFootprint = frame->layout;
    target.PlacedFootprint.Offset = with_modules ? frame->second_offset : 0;
    commands->CopyTextureRegion(&target, 0, 0, 0, &source, nullptr);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    commands->ResourceBarrier(1, &barrier);
}

void submit(Readback* frame, UINT64 fence) {
    if (!frame)
        return;
    frame->fence = fence;
    constexpr double interval = 1000.0 / kFootageRate;
    if (!last || frame->stamp.session != last->session) {
        next_sample = frame->stamp.time + interval;
    } else {
        const double elapsed = std::max(0.0, frame->stamp.time - next_sample);
        next_sample += (std::floor(elapsed / interval) + 1) * interval;
    }
    last = frame->stamp;
}

void drain(ID3D12Fence* fence) {
    const auto completed = fence->GetCompletedValue();
    if (completed == UINT64_MAX)
        return;
    std::array<Readback*, readbacks.size()> ordered{};
    for (std::size_t i = 0; i < ordered.size(); ++i)
        ordered[i] = &readbacks[i];
    std::ranges::sort(ordered, {}, [](const Readback* frame) { return frame->fence; });

    for (auto* frame : ordered) {
        if (!frame->fence || frame->fence > completed)
            continue;
        if (!encoder.ready())
            break;
        frame->fence = 0;
        encoder.push(*frame);
    }
}

void reset() {
    for (auto& frame : readbacks) {
        if (!frame.fence)
            frame = {};
    }
}

void stop() {
    encoder.stop();
    readbacks = {};
    last.reset();
}

}
