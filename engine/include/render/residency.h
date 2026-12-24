#pragma once

#include <algorithm>
#include <atomic>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <shared_mutex>
#include <vector>

#include "resource.h"
#include "queue.h"
#include "../unicmd/unicmds.h"
#include "../unicmd/copy_cmd_list.h"

namespace Prism {
    constexpr static uint64_t kUploadRingBufferSize = 64ull * 1024 * 1024;
    struct UploadRingBuffer {
        struct Slice {
            uint64_t offset;
            uint64_t consumed;
            uint8_t* ptr;
        };

        explicit UploadRingBuffer(ResourceManager& res_mgr, uint64_t capacity = kUploadRingBufferSize)
            : res_mgr_(res_mgr), capacity_(capacity),
              buffer_res_(res_mgr.DeclareResource("UploadRingBuffer", ResourceManager::BufferDesc(capacity),
                  ResourceLifetimeType::PERSIST, ResourceMemoryType::UPLOAD, 1)) {
            res_mgr_.InstancingResource(buffer_res_);
            mapped_ptr_ = static_cast<uint8_t*>(buffer_res_->GetMapped(0));
        }
        NO_COPY_MOVE(UploadRingBuffer);

        ~UploadRingBuffer() {
            if (buffer_res_ != nullptr) res_mgr_.DestroyResource(buffer_res_);
        }

        uint64_t Available() const { return capacity_ - used_; }
        uint64_t Used() const { return used_; }
        uint64_t Capacity() const { return capacity_; }
        VirtualResourceHandle GetResource() const { return buffer_res_; }

        void ReclaimCompleted(const Fence& copy_fence) {
            while (!inflight_batches_.empty() && copy_fence.IsCompleted(inflight_batches_.front().fence_value)) {
                const uint64_t consumed = inflight_batches_.front().consumed;
                head_ = (head_ + consumed) % capacity_;
                used_ -= consumed;
                if (used_ == 0) head_ = tail_ = 0;
                inflight_batches_.pop_front();
            }
        }

        std::optional<Slice> AllocateSlice(uint64_t bytes, uint64_t alignment = 256) {
            if (bytes == 0 || bytes > capacity_) return std::nullopt;
            if (used_ == 0) head_ = tail_ = 0;

            const uint64_t aligned_tail = (tail_ + alignment - 1) & ~(alignment - 1);
            if (aligned_tail + bytes <= capacity_) {
                const uint64_t consumed = (aligned_tail - tail_) + bytes;
                if (used_ + consumed > capacity_) return std::nullopt;
                tail_ = (aligned_tail + bytes) % capacity_;
                used_ += consumed;
                return Slice { .offset = aligned_tail, .consumed = consumed, .ptr = mapped_ptr_ + aligned_tail };
            }

            const uint64_t consumed = (capacity_ - tail_) + bytes;
            if (used_ + consumed > capacity_) return std::nullopt;
            tail_ = bytes % capacity_;
            used_ += consumed;
            return Slice { .offset = 0, .consumed = consumed, .ptr = mapped_ptr_ };
        }

        void CommitFence(uint64_t consumed, uint64_t fence_value) {
            if (consumed > 0) inflight_batches_.push_back({ .consumed = consumed, .fence_value = fence_value });
        }
    private:
        struct InflightBatch {
            uint64_t consumed;
            uint64_t fence_value;
        };

        ResourceManager& res_mgr_;
        uint64_t capacity_;
        VirtualResourceHandle buffer_res_;
        uint8_t* mapped_ptr_ { nullptr };
        uint64_t head_ {};
        uint64_t tail_ {};
        uint64_t used_ {};
        std::deque<InflightBatch> inflight_batches_;
    };

    enum class ResidencyState : uint8_t {
        Unloaded,
        Queued,
        Disk_IO,
        MemoryReady,
        GRAM_IO,
        Resident,
        Evicting,
    };

    struct ResidencyLoadAssets {
        struct BufferDesc {
            std::string alias;
            FixedByteBuffer data;
            D3D12_RESOURCE_FLAGS flags { D3D12_RESOURCE_FLAG_NONE };
        };

        struct TextureDesc {
            std::string alias;
            D3D12_RESOURCE_DESC desc;
            std::vector<FixedByteBuffer> subresources;
        };

        std::vector<BufferDesc> buffers;
        std::vector<TextureDesc> textures;
        std::atomic<bool> ready { false };

        void Clear() {
            buffers.clear();
            textures.clear();
            ready.store(false, std::memory_order_release);
        }
    };

    struct ResidencyUploadAssets {
        std::vector<VirtualResourceHandle> buffers;
        std::vector<VirtualResourceHandle> textures;
        uint32_t bindless_base_slot { 0 };
        uint32_t bindless_count { 0 };
        bool ready { false };
    };

    template<typename T>
    concept IsResidencyAssets = requires(T& t, BufferAllocator& alloc, ResidencyLoadAssets& load, const ResidencyUploadAssets& upload) {
        t.BindLoaded(alloc, load);
        t.BindUploaded(upload);
    };

    template<typename T>
    struct ResidencyAssetsHandle {
        void* ptr { nullptr };
        explicit operator bool() const noexcept { return ptr != nullptr; }
    };

    class ResidencyManager {
        struct UploadBatch {
            UniCopyCommandList cmd;
            uint64_t consumed { 0 };
            uint32_t count { 0 };

            bool Empty() const { return count == 0; }
        };

        struct UploadCursor {
            uint32_t buffer_idx { 0 };
            uint32_t texture_idx { 0 };
            uint32_t subresource_idx { 0 };

            void Reset() { buffer_idx = texture_idx = subresource_idx = 0; }
        };

        struct TrackedAssets : SynchronizedAccess<TrackedAssets> {
            std::unique_ptr<void, void(*)(void*)> asset_owner;
            MoveOnlyFunction<void(void*, BufferAllocator&, ResidencyLoadAssets&)> load_fn;
            MoveOnlyFunction<void(void*, const ResidencyUploadAssets&)> bind_fn;
            ResidencyState state { ResidencyState::Unloaded };
            bool pinned { false };
            bool gpu_allocated { false };
            bool bindless_allocated { false };
            uint64_t vram_bytes { 0 };
            uint64_t last_ref_frame { 0 };
            uint64_t resident_since_frame { 0 };
            uint64_t upload_fence { 0 };
            UploadCursor cursor {};
            ResidencyLoadAssets loaded {};
            ResidencyUploadAssets uploaded {};

            TrackedAssets(
                std::unique_ptr<void, void(*)(void*)>&& owner,
                MoveOnlyFunction<void(void*, BufferAllocator&, ResidencyLoadAssets&)>&& load,
                MoveOnlyFunction<void(void*, const ResidencyUploadAssets&)>&& bind)
                : asset_owner(std::move(owner)), load_fn(std::move(load)), bind_fn(std::move(bind)) {}
        };

        UploadBatch BeginUploadBatch() {
            upload_buffer_.ReclaimCompleted(copy_queue_.GetQueueFence());
            return UploadBatch { .cmd = copy_queue_.CreateCommandList(io_buf_alloc_) };
        }

        bool TryStageBuffer(UploadBatch& batch, const void* data, uint64_t size, VirtualResourceHandle dst, uint64_t dst_offset = 0) {
            if (size > upload_buffer_.Capacity()) {
                LFATAL("Cannot stage buffer into UploadRingBuffer: size {} exceeds capacity {}", size, upload_buffer_.Capacity());
            }
            auto slice = upload_buffer_.AllocateSlice(size, 256);
            if (!slice) return false;
            std::memcpy(slice->ptr, data, size);
            UniBufferCopyRegion region {
                .src = upload_buffer_.GetResource(),
                .dst = dst,
                .src_offset = slice->offset,
                .dst_offset = dst_offset,
                .size = size,
                .copy_mask = 1ull
            };
            batch.cmd.CopyBuffer(region);
            batch.consumed += slice->consumed;
            ++batch.count;
            return true;
        }

        bool TryStageTexture(UploadBatch& batch, const void* data, uint64_t data_size, VirtualResourceHandle dst, uint32_t dst_subresource = 0) {
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint {};
            UINT num_rows = 0;
            UINT64 row_size_bytes = 0;
            UINT64 total_bytes = 0;
            copy_queue_.GetDevice()->GetCopyableFootprints(&dst->desc, dst_subresource, 1, 0, &footprint, &num_rows, &row_size_bytes, &total_bytes);
            if (total_bytes > upload_buffer_.Capacity()) {
                LFATAL("Cannot stage texture into UploadRingBuffer: size {} exceeds capacity {}", total_bytes, upload_buffer_.Capacity());
            }
            auto slice = upload_buffer_.AllocateSlice(total_bytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
            if (!slice) return false;

            const uint8_t* src_ptr = static_cast<const uint8_t*>(data);
            if (data_size == total_bytes && footprint.Footprint.RowPitch == row_size_bytes) {
                std::memcpy(slice->ptr, src_ptr, total_bytes);
            } else {
                for (UINT row = 0; row < num_rows; ++row) {
                    std::memcpy(slice->ptr + row * footprint.Footprint.RowPitch, src_ptr + row * row_size_bytes, row_size_bytes);
                }
            }
            UniTextureCopyRegion region {
                .src = upload_buffer_.GetResource(),
                .dst = dst,
                .src_subresource = 0,
                .dst_subresource = dst_subresource,
                .width = footprint.Footprint.Width,
                .height = footprint.Footprint.Height,
                .depth = footprint.Footprint.Depth,
                .buffer_offset = slice->offset,
                .copy_mask = 1ull
            };
            batch.cmd.CopyTexture(region);
            batch.consumed += slice->consumed;
            ++batch.count;
            return true;
        }

        bool TryStageResource(UploadBatch& batch, const void* data, uint64_t data_size, VirtualResourceHandle dst, uint64_t dst_offset = 0, uint32_t dst_subresource = 0) {
            if (dst->desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER) {
                return TryStageBuffer(batch, data, data_size, dst, dst_offset);
            }
            return TryStageTexture(batch, data, data_size, dst, dst_subresource);
        }

        std::optional<uint64_t> FinishUploadBatch(UploadBatch& batch) {
            if (batch.Empty()) return std::nullopt;
            batch.cmd.Close();
            auto sync = copy_queue_.Commit(batch.cmd);
            const uint64_t fence_val = sync.GetFenceValue();
            upload_buffer_.CommitFence(batch.consumed, fence_val);
            return fence_val;
        }

        bool StageTrackedAsset(UploadBatch& batch, TrackedAssets& track) {
            auto& loaded = track.loaded;
            auto& uploaded = track.uploaded;
            auto& cursor = track.cursor;
            while (cursor.buffer_idx < loaded.buffers.size()) {
                auto& b = loaded.buffers[cursor.buffer_idx];
                if (!TryStageBuffer(batch, b.data.Data(), b.data.GetReadLimit(), uploaded.buffers[cursor.buffer_idx])) return false;
                ++cursor.buffer_idx;
            }
            while (cursor.texture_idx < loaded.textures.size()) {
                auto& t = loaded.textures[cursor.texture_idx];
                while (cursor.subresource_idx < t.subresources.size()) {
                    auto& sr = t.subresources[cursor.subresource_idx];
                    if (!TryStageTexture(batch, sr.Data(), sr.GetReadLimit(), uploaded.textures[cursor.texture_idx], cursor.subresource_idx)) return false;
                    ++cursor.subresource_idx;
                }
                cursor.subresource_idx = 0;
                ++cursor.texture_idx;
            }
            return true;
        }

        uint64_t CalcAssetVRAMBytes(const ResidencyLoadAssets& loaded) const {
            uint64_t total = 0;
            for (const auto& b : loaded.buffers) {
                total += res_mgr_.CalcResourceSize(ResourceManager::BufferDesc(b.data.GetReadLimit(), b.flags), 1);
            }
            for (const auto& t : loaded.textures) {
                total += res_mgr_.CalcResourceSize(t.desc, 1);
            }
            return total;
        }

        bool AreResourcesIdle(const ResidencyUploadAssets& uploaded) const {
            for (auto h : uploaded.buffers) if (!res_mgr_.IsResourceIdle(h)) return false;
            for (auto h : uploaded.textures) if (!res_mgr_.IsResourceIdle(h)) return false;
            return true;
        }

        bool TryEvictForBudget(const std::vector<std::pair<void*, TrackedAssets*>>& snapshot, const TrackedAssets* exclude, uint64_t required_bytes, uint64_t current_frame) {
            struct Candidate {
                TrackedAssets* track;
                uint64_t last_ref;
                uint64_t vram;
            };
            std::vector<Candidate> candidates;
            bool has_evicting = false;
            for (auto& [_, t] : snapshot) {
                if (t == exclude) continue;
                t->Access([&](TrackedAssets& track) {
                    if (track.state == ResidencyState::Evicting) {
                        has_evicting = true;
                    } else if (track.state == ResidencyState::Resident && !track.pinned &&
                               track.last_ref_frame < current_frame &&
                               current_frame - track.resident_since_frame >= min_residency_frames_) {
                        candidates.push_back({ &track, track.last_ref_frame, track.vram_bytes });
                    }
                });
            }
            std::ranges::sort(candidates, [](const Candidate& a, const Candidate& b) { return a.last_ref < b.last_ref; });

            uint64_t planned_free = 0;
            const uint64_t need_to_free = (used_vram_ + required_bytes > vram_budget_) ? (used_vram_ + required_bytes - vram_budget_) : 0;
            for (const auto& c : candidates) {
                if (planned_free >= need_to_free) break;
                c.track->Access([&](TrackedAssets& track) {
                    if (track.state == ResidencyState::Resident && !track.pinned) {
                        track.state = ResidencyState::Evicting;
                        track.uploaded.ready = false;
                        planned_free += track.vram_bytes;
                        has_evicting = true;
                    }
                });
            }
            return has_evicting;
        }

        TrackedAssets* FindTracked(void* ptr) {
            std::shared_lock lock(map_mtx_);
            auto it = tracked_assets_.find(ptr);
            return it != tracked_assets_.end() ? &it->second : nullptr;
        }

        RenderContext& rctx_;
        ResourceManager& res_mgr_;
        BindlessHeap& bindless_heap_;
        CommandQueue<UniCopyCommandList>& copy_queue_;
        UploadRingBuffer upload_buffer_;
        TLSFAllocator<HeapAllocator>& io_alloc_;
        BufferAllocatorAdapter<TLSFAllocator<HeapAllocator>> io_buf_alloc_ { io_alloc_ };
        uint64_t vram_budget_;
        uint64_t used_vram_ { 0 };
        uint64_t min_residency_frames_ { 60 };
        mutable std::shared_mutex map_mtx_;
        std::map<void*, TrackedAssets> tracked_assets_;

    public:
        ResidencyManager(RenderContext& rctx, ResourceManager& res_mgr, BindlessHeap& bindless_heap,
            CommandQueue<UniCopyCommandList>& copy_queue, TLSFAllocator<HeapAllocator>& io_alloc,
            uint64_t vram_budget = 512ull * 1024 * 1024, uint64_t min_residency_frames = 60)
            : rctx_(rctx), res_mgr_(res_mgr), bindless_heap_(bindless_heap), copy_queue_(copy_queue),
              upload_buffer_(res_mgr_), io_alloc_(io_alloc), vram_budget_(vram_budget), min_residency_frames_(min_residency_frames) {}
        NO_COPY_MOVE(ResidencyManager);

        uint64_t GetUsedVRAM() const { return used_vram_; }
        uint64_t GetVRAMBudget() const { return vram_budget_; }

        template<typename T, typename... Args>
        requires IsResidencyAssets<T>
        ResidencyAssetsHandle<T> Register(Args&&... args) {
            auto* raw = new T(std::forward<Args>(args)...);
            std::unique_ptr<void, void(*)(void*)> owner(raw, [](void* p) { delete static_cast<T*>(p); });
            MoveOnlyFunction<void(void*, BufferAllocator&, ResidencyLoadAssets&)> load_fn = [](void* p, BufferAllocator& alloc, ResidencyLoadAssets& load) {
                static_cast<T*>(p)->BindLoaded(alloc, load);
            };
            MoveOnlyFunction<void(void*, const ResidencyUploadAssets&)> bind_fn = [](void* p, const ResidencyUploadAssets& upload) {
                static_cast<T*>(p)->BindUploaded(upload);
            };
            std::unique_lock lock(map_mtx_);
            auto [it, succ] = tracked_assets_.try_emplace(raw, std::move(owner), std::move(load_fn), std::move(bind_fn));
            if (!succ) LFATAL("Failed to register residency assets");
            return ResidencyAssetsHandle<T> { .ptr = raw };
        }

        template<typename T>
        requires IsResidencyAssets<T>
        std::optional<T*> Acquire(ResidencyAssetsHandle<T> handle) {
            auto* tracked = FindTracked(handle.ptr);
            if (tracked == nullptr) LFATAL("Invalid ResidencyAssetsHandle passed to Acquire");
            const uint64_t current_frame = rctx_.GetTotalFrames();
            std::optional<T*> result = std::nullopt;
            tracked->Access([&](TrackedAssets& track) {
                track.last_ref_frame = current_frame;
                if (track.state == ResidencyState::Unloaded) {
                    track.state = ResidencyState::Queued;
                } else if (track.state == ResidencyState::Resident) {
                    result = static_cast<T*>(handle.ptr);
                }
            });
            return result;
        }

        template<typename T>
        void Prefetch(ResidencyAssetsHandle<T> handle) {
            auto* tracked = FindTracked(handle.ptr);
            if (tracked == nullptr) return;
            tracked->Access([&](TrackedAssets& track) {
                track.last_ref_frame = rctx_.GetTotalFrames();
                if (track.state == ResidencyState::Unloaded) track.state = ResidencyState::Queued;
            });
        }

        template<typename T>
        void Evict(ResidencyAssetsHandle<T> handle) {
            auto* tracked = FindTracked(handle.ptr);
            if (tracked == nullptr) return;
            tracked->Access([&](TrackedAssets& track) {
                if (track.state == ResidencyState::Resident) {
                    track.state = ResidencyState::Evicting;
                    track.uploaded.ready = false;
                }
            });
        }

        template<typename T>
        void Pin(ResidencyAssetsHandle<T> handle, bool pinned) {
            auto* tracked = FindTracked(handle.ptr);
            if (tracked == nullptr) return;
            tracked->Access([&](TrackedAssets& track) { track.pinned = pinned; });
        }

        void Drive() {
            std::vector<std::pair<void*, TrackedAssets*>> snapshot;
            {
                std::shared_lock lock(map_mtx_);
                snapshot.reserve(tracked_assets_.size());
                for (auto& [ptr, t] : tracked_assets_) snapshot.emplace_back(ptr, &t);
            }

            const uint64_t current_frame = rctx_.GetTotalFrames();
            const auto& copy_fence = copy_queue_.GetQueueFence();

            for (auto& [_, t] : snapshot) {
                t->Access([&](TrackedAssets& track) {
                    if (track.state != ResidencyState::Evicting) return;
                    if (!AreResourcesIdle(track.uploaded)) return;
                    if (track.bindless_allocated) {
                        for (uint32_t i = 0; i < track.uploaded.bindless_count; ++i) {
                            bindless_heap_.EvictHandle(track.uploaded.bindless_base_slot + i);
                        }
                    }
                    for (auto h : track.uploaded.buffers) res_mgr_.DestroyResource(h);
                    for (auto h : track.uploaded.textures) res_mgr_.DestroyResource(h);
                    track.uploaded.buffers.clear();
                    track.uploaded.textures.clear();
                    track.uploaded.ready = false;
                    track.loaded.Clear();
                    track.cursor.Reset();
                    used_vram_ = (used_vram_ >= track.vram_bytes) ? (used_vram_ - track.vram_bytes) : 0;
                    track.vram_bytes = 0;
                    track.gpu_allocated = false;
                    track.state = ResidencyState::Unloaded;
                });
            }

            for (auto& [ptr, t] : snapshot) {
                t->Access([&](TrackedAssets& track) {
                    if (track.state != ResidencyState::GRAM_IO) return;
                    if (!copy_fence.IsCompleted(track.upload_fence)) return;
                    for (uint32_t i = 0; i < track.uploaded.textures.size(); ++i) {
                        bindless_heap_.BindHandle(track.uploaded.bindless_base_slot + i, track.uploaded.textures[i]);
                    }
                    track.uploaded.ready = true;
                    track.bind_fn(ptr, track.uploaded);
                    track.resident_since_frame = current_frame;
                    track.state = ResidencyState::Resident;
                });
            }

            for (auto& [ptr, t] : snapshot) {
                bool should_load = false;
                t->Access([&](TrackedAssets& track) {
                    if (track.state == ResidencyState::Queued) {
                        track.loaded.Clear();
                        track.state = ResidencyState::Disk_IO;
                        should_load = true;
                    }
                });
                if (should_load) {
                    t->load_fn(ptr, io_buf_alloc_, t->loaded);
                }
            }

            auto batch = BeginUploadBatch();
            std::vector<TrackedAssets*> batch_completed;

            for (auto& [_, t] : snapshot) {
                bool ring_full = false;
                t->Access([&](TrackedAssets& track) {
                    if (track.state == ResidencyState::Disk_IO) {
                        if (!track.loaded.ready.load(std::memory_order_acquire)) return;
                        track.vram_bytes = CalcAssetVRAMBytes(track.loaded);
                        track.state = ResidencyState::MemoryReady;
                    }
                    if (track.state != ResidencyState::MemoryReady) return;

                    if (!track.gpu_allocated) {
                        if (used_vram_ + track.vram_bytes > vram_budget_) {
                            const bool has_evicting = TryEvictForBudget(snapshot, &track, track.vram_bytes, current_frame);
                            if (used_vram_ + track.vram_bytes > vram_budget_) {
                                if (has_evicting || used_vram_ > 0) return;
                                LWARN("Single residency asset ({} bytes) exceeds total VRAM budget ({} bytes), allowing allocation", track.vram_bytes, vram_budget_);
                            }
                        }
                        track.uploaded.buffers.resize(track.loaded.buffers.size());
                        for (size_t i = 0; i < track.loaded.buffers.size(); ++i) {
                            const auto& src = track.loaded.buffers[i];
                            auto h = res_mgr_.DeclareResource(src.alias, ResourceManager::BufferDesc(src.data.GetReadLimit(), src.flags),
                                ResourceLifetimeType::PERSIST, ResourceMemoryType::REMOTE, 1);
                            res_mgr_.InstancingResource(h);
                            track.uploaded.buffers[i] = h;
                        }
                        track.uploaded.textures.resize(track.loaded.textures.size());
                        for (size_t i = 0; i < track.loaded.textures.size(); ++i) {
                            const auto& src = track.loaded.textures[i];
                            auto h = res_mgr_.DeclareResource(src.alias, src.desc, ResourceLifetimeType::PERSIST, ResourceMemoryType::REMOTE, 1);
                            res_mgr_.InstancingResource(h);
                            track.uploaded.textures[i] = h;
                        }
                        if (!track.uploaded.textures.empty() && !track.bindless_allocated) {
                            track.uploaded.bindless_count = static_cast<uint32_t>(track.uploaded.textures.size());
                            track.uploaded.bindless_base_slot = static_cast<uint32_t>(bindless_heap_.AllocateRange(track.uploaded.bindless_count));
                            track.bindless_allocated = true;
                        }
                        used_vram_ += track.vram_bytes;
                        track.gpu_allocated = true;
                    }

                    if (StageTrackedAsset(batch, track)) {
                        track.loaded.Clear();
                        track.cursor.Reset();
                        batch_completed.push_back(&track);
                    } else {
                        ring_full = true;
                    }
                });
                if (ring_full) break;
            }

            if (auto fence_val = FinishUploadBatch(batch)) {
                for (auto* track : batch_completed) {
                    track->Access([&](TrackedAssets& tr) {
                        tr.upload_fence = *fence_val;
                        tr.state = ResidencyState::GRAM_IO;
                    });
                }
            } else {
                for (auto* track : batch_completed) {
                    track->Access([&](TrackedAssets& tr) {
                        tr.upload_fence = 0;
                        tr.state = ResidencyState::GRAM_IO;
                    });
                }
            }

            res_mgr_.CleanResource();
        }
    };
}