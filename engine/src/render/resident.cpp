#include "../../include/render/resident.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>

namespace Prism {
    FileSource::FileSource(const std::string& path) : path_(path) {
        handle_ = CreateFileW(StringToWString(path).c_str(), GENERIC_READ, FILE_SHARE_READ,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) LFATAL("FileSource: failed to open '{}'", path);
        LARGE_INTEGER li {};
        if (!GetFileSizeEx(handle_, &li)) LFATAL("FileSource: failed to query size of '{}'", path);
        size_ = static_cast<uint64_t>(li.QuadPart);
    }

    FileSource::FileSource(FileSource&& other) noexcept
        : handle_(std::exchange(other.handle_, INVALID_HANDLE_VALUE)),
          size_(std::exchange(other.size_, 0)),
          path_(std::move(other.path_)) {}

    bool FileSource::Valid() const noexcept { return handle_ != INVALID_HANDLE_VALUE; }
    uint64_t FileSource::Size() const noexcept { return size_; }
    const std::string& FileSource::Path() const noexcept { return path_; }

    FixedByteBuffer FileSource::ReadAt(BufferAllocator& alloc, uint64_t offset, uint64_t bytes) const {
        RUNTIME_ASSERT(Valid() && offset <= size_ && bytes <= size_ - offset);
        FixedByteBuffer out(alloc, bytes);
        uint64_t total_read = 0;
        while (total_read < bytes) {
            const uint64_t cur_off = offset + total_read;
            const DWORD to_read = static_cast<DWORD>(std::min<uint64_t>(bytes - total_read, std::numeric_limits<DWORD>::max()));
            OVERLAPPED ov {};
            ov.Offset = static_cast<DWORD>(cur_off & 0xFFFFFFFFull);
            ov.OffsetHigh = static_cast<DWORD>(cur_off >> 32);
            DWORD read_bytes = 0;
            if (!ReadFile(handle_, out.Data() + total_read, to_read, &read_bytes, &ov) || read_bytes == 0) {
                LFATAL("FileSource: ReadFile failed on '{}' at offset {} ({} bytes)", path_, cur_off, to_read);
            }
            total_read += read_bytes;
        }
        out.SetReadLimit(bytes);
        out.SetWriteLimit(bytes);
        return out;
    }

    FileSource::~FileSource() {
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
    }

    StreamingAssetsManager::IOWorker::IOWorker(StreamingAssetsManager* self) : self_(*self) {}
    StreamingAssetsManager::IOWorker::IOWorker(IOWorker&& other) noexcept
        : self_(other.self_), pending_requests_(std::move(other.pending_requests_)) {}

    void StreamingAssetsManager::IOWorker::Dispatch() {
        if (pending_requests_.empty()) return;
        auto req = std::move(pending_requests_.front());
        pending_requests_.pop_front();
        auto buf = req.file_source->ReadAt(self_.dma_.GetBufferAllocator(), req.file_offset, req.byte_size);
        std::lock_guard lock(self_.io_done_mtx_);
        self_.io_done_.push_back(IOResult { .handle = req.handle, .data = std::move(buf) });
    }

    void StreamingAssetsManager::EvictChunk(ChunkEntry& chunk) {
        if (chunk.state != StreamingState::Resident) return;
        if (chunk.bindless_slot.has_value()) bindless_heap_.DeinstanceResident(*chunk.bindless_slot);
        resident_mgr_.MakeResidentEvicted(chunk.resource);
        chunk.dma_handles.clear();
        chunk.staging_buffer.reset();
        chunk.state = StreamingState::Unloaded;
    }

    void StreamingAssetsManager::EvictIfNeeded(uint64_t target_free_bytes, uint64_t current_frame, bool force_ignore_grace) {
        if (resident_mgr_.GetAvailableBytes() >= target_free_bytes) return;
        std::vector<ChunkEntry*> candidates;
        for (auto& [_, c] : chunks_) {
            if (c.state != StreamingState::Resident || c.pin_count > 0 || c.file_source == nullptr) continue;
            if (c.last_used_frame >= current_frame) continue;
            if (!force_ignore_grace && (current_frame - c.last_used_frame) < config_.evict_grace_frames) continue;
            candidates.push_back(&c);
        }
        std::ranges::sort(candidates, [](const ChunkEntry* a, const ChunkEntry* b) {
            if (a->last_used_frame != b->last_used_frame) return a->last_used_frame < b->last_used_frame;
            return a->priority < b->priority;
        });
        uint64_t freed_estimate = 0;
        const uint64_t avail = resident_mgr_.GetAvailableBytes();
        for (auto* c : candidates) {
            if (avail + freed_estimate >= target_free_bytes) break;
            freed_estimate += c->estimated_vram_bytes;
            EvictChunk(*c);
        }
    }

    void StreamingAssetsManager::SubmitChunkUpload(ChunkEntry& chunk) {
        RUNTIME_ASSERT(chunk.staging_buffer.has_value() && chunk.resource->Instanced());
        auto staging = std::move(*chunk.staging_buffer);
        chunk.staging_buffer.reset();
        chunk.dma_handles.clear();

        if (chunk.kind == StreamingResourceKind::Buffer) {
            const uint64_t max_slice = std::max<uint64_t>(64 * 1024, std::min<uint64_t>(4 * 1024 * 1024, dma_.GetUploadRingBufferCapacity() / 4));
            const uint64_t total_size = staging.GetReadLimit();
            if (total_size <= max_slice) {
                chunk.dma_handles.push_back(dma_.UploadBuffer(std::move(staging), chunk.resource,
                    DMACopyEngine::CopyBufferRegionInfo::UploadInfo(0, total_size, 0, 0)));
            } else {
                for (uint64_t off = 0; off < total_size; off += max_slice) {
                    const uint64_t len = std::min(max_slice, total_size - off);
                    FixedByteBuffer slice_buf(dma_.GetBufferAllocator(), len);
                    std::memcpy(slice_buf.Data(), staging.Data() + off, len);
                    chunk.dma_handles.push_back(dma_.UploadBuffer(std::move(slice_buf), chunk.resource,
                        DMACopyEngine::CopyBufferRegionInfo::UploadInfo(0, len, off, 0)));
                }
            }
        } else {
            const uint16_t mips = chunk.resource->desc.MipLevels;
            uint64_t src_off = 0;
            for (uint16_t mip = 0; mip < mips; ++mip) {
                D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp {};
                UINT num_rows = 0;
                UINT64 row_bytes = 0, total_bytes = 0;
                device_->GetCopyableFootprints(&chunk.resource->desc, mip, 1, 0, &fp, &num_rows, &row_bytes, &total_bytes);
                const uint64_t packed_size = row_bytes * num_rows;
                RUNTIME_ASSERT(src_off + packed_size <= staging.GetReadLimit());
                FixedByteBuffer mip_buf(dma_.GetBufferAllocator(), packed_size);
                std::memcpy(mip_buf.Data(), staging.Data() + src_off, packed_size);
                chunk.dma_handles.push_back(dma_.UploadTexture(std::move(mip_buf), chunk.resource,
                    DMACopyEngine::CopyTextureRegionInfo::UploadInfo(0, mip, 0)));
                src_off += packed_size;
            }
        }
        chunk.state = StreamingState::Uploading;
        uploading_chunks_.push_back(chunk.handle);
    }

    StreamingAssetsManager::StreamingAssetsManager(DXDevice& device, PersistResourceManager& persist_mgr, ResidentResourceManager& resident_mgr,
        BindlessHeap& bindless_heap, DMACopyEngine& dma, WorkerGroup& wg, StreamingBudgetConfig config)
        : device_(device), persist_mgr_(persist_mgr), resident_mgr_(resident_mgr),
          bindless_heap_(bindless_heap), dma_(dma), wg_(wg),
          config_(config), io_handle_(wg_.Add(IOWorker(this))) {
        fallback_tex_ = persist_mgr_.CreatePersistResource("StreamingAssetsManager/Fallback1x1",
            ResourceDescHelper::Texture2D(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 1), 1, UniResourceStates::COMMON);
        FixedByteBuffer pixel(dma_.GetBufferAllocator(), 4);
        constexpr uint8_t white[4] { 255, 255, 255, 255 };
        std::memcpy(pixel.Data(), white, 4);
        dma_.UploadTexture(std::move(pixel), fallback_tex_, DMACopyEngine::CopyTextureRegionInfo::UploadInfo(0, 0, 0));
        dma_.Flush();
    }

    PersistResourceHandle StreamingAssetsManager::GetFallbackTexture() const noexcept { return fallback_tex_; }

    StreamingChunkHandle StreamingAssetsManager::RegisterChunk(const StreamingChunkDesc& desc) {
        RUNTIME_ASSERT(desc.resource != nullptr && desc.file_source != nullptr && desc.file_source->Valid());
        const StreamingChunkHandle h = next_handle_++;
        chunks_.emplace(h, ChunkEntry {
            .handle = h,
            .resource = desc.resource,
            .bindless_slot = desc.bindless_slot,
            .kind = desc.kind,
            .file_source = desc.file_source,
            .file_offset = desc.file_offset,
            .byte_size = desc.byte_size,
            .estimated_vram_bytes = resident_mgr_.CalcResourceSize(desc.resource->desc, desc.resource->layers),
            .state = StreamingState::Unloaded,
            .pin_count = desc.pinned ? 1u : 0u
        });
        return h;
    }

    StreamingChunkHandle StreamingAssetsManager::RegisterMemoryChunk(ResidentResourceHandle resource, std::optional<BindlessHeap::Handle> bindless_slot,
        StreamingResourceKind kind, FixedByteBuffer&& data, bool pinned) {
        RUNTIME_ASSERT(resource != nullptr);
#ifndef NDEBUG
        RUNTIME_ASSERT(&data.GetAllocator() == &dma_.GetBufferAllocator());
#endif
        const StreamingChunkHandle h = next_handle_++;
        const uint64_t sz = data.GetReadLimit();
        chunks_.emplace(h, ChunkEntry {
            .handle = h,
            .resource = resource,
            .bindless_slot = bindless_slot,
            .kind = kind,
            .byte_size = sz,
            .estimated_vram_bytes = resident_mgr_.CalcResourceSize(resource->desc, resource->layers),
            .state = StreamingState::ReadyToUpload,
            .pin_count = pinned ? 1u : 0u,
            .staging_buffer = std::move(data)
        });
        ready_to_upload_.push_back(h);
        return h;
    }

    void StreamingAssetsManager::Acquire(StreamingChunkHandle h, float priority, uint64_t current_frame) {
        auto it = chunks_.find(h);
        if (it == chunks_.end()) return;
        auto& c = it->second;
        c.last_used_frame = current_frame;
        if (priority > c.priority) c.priority = priority;
        if (c.state == StreamingState::Unloaded && c.file_source != nullptr) {
            c.state = StreamingState::QueuedIO;
            wanted_chunks_.push_back(h);
        }
    }

    void StreamingAssetsManager::Pin(StreamingChunkHandle h) {
        if (auto it = chunks_.find(h); it != chunks_.end()) ++it->second.pin_count;
    }

    void StreamingAssetsManager::Unpin(StreamingChunkHandle h) {
        if (auto it = chunks_.find(h); it != chunks_.end() && it->second.pin_count > 0) --it->second.pin_count;
    }

    StreamingState StreamingAssetsManager::GetState(StreamingChunkHandle h) const {
        auto it = chunks_.find(h);
        return it == chunks_.end() ? StreamingState::Unloaded : it->second.state;
    }

    bool StreamingAssetsManager::IsResident(StreamingChunkHandle h) const {
        return GetState(h) == StreamingState::Resident;
    }

    void StreamingAssetsManager::Update(uint64_t current_frame) {
        std::erase_if(uploading_chunks_, [&](StreamingChunkHandle h) {
            auto it = chunks_.find(h);
            if (it == chunks_.end()) return true;
            auto& c = it->second;
            for (auto dh : c.dma_handles) {
                if (!dma_.IsCompleted(dh)) return false;
            }
            c.dma_handles.clear();
            if (c.bindless_slot.has_value()) bindless_heap_.InstancingResident(*c.bindless_slot);
            c.state = StreamingState::Resident;
            return true;
        });

        {
            std::deque<IOResult> done;
            {
                std::lock_guard lock(io_done_mtx_);
                done.swap(io_done_);
            }
            for (auto& res : done) {
                auto it = chunks_.find(res.handle);
                if (it == chunks_.end()) continue;
                it->second.staging_buffer.emplace(std::move(res.data));
                it->second.state = StreamingState::ReadyToUpload;
                ready_to_upload_.push_back(res.handle);
            }
        }

        const uint64_t cap = resident_mgr_.GetCapacity();
        const uint64_t high_limit = static_cast<uint64_t>(static_cast<double>(cap) * config_.high_watermark);
        const uint64_t low_limit = static_cast<uint64_t>(static_cast<double>(cap) * config_.low_watermark);
        if (resident_mgr_.GetUsedBytes() > high_limit) EvictIfNeeded(cap - low_limit, current_frame, false);

        std::ranges::sort(ready_to_upload_, [&](StreamingChunkHandle a, StreamingChunkHandle b) {
            return chunks_.at(a).priority > chunks_.at(b).priority;
        });
        std::erase_if(ready_to_upload_, [&](StreamingChunkHandle h) {
            auto it = chunks_.find(h);
            if (it == chunks_.end()) return true;
            auto& c = it->second;
            if (!resident_mgr_.MakeResidentInstanced(c.resource)) {
                EvictIfNeeded(c.estimated_vram_bytes, current_frame, false);
                if (!resident_mgr_.MakeResidentInstanced(c.resource)) {
                    EvictIfNeeded(c.estimated_vram_bytes, current_frame, true);
                    if (!resident_mgr_.MakeResidentInstanced(c.resource)) return false;
                }
            }
            SubmitChunkUpload(c);
            return true;
        });

        if (!wanted_chunks_.empty()) {
            std::ranges::sort(wanted_chunks_, [&](StreamingChunkHandle a, StreamingChunkHandle b) {
                return chunks_.at(a).priority > chunks_.at(b).priority;
            });
            std::vector<IORequest> to_dispatch;
            uint64_t io_bytes = 0;
            uint32_t io_count = 0;
            std::erase_if(wanted_chunks_, [&](StreamingChunkHandle h) {
                auto it = chunks_.find(h);
                if (it == chunks_.end() || it->second.state != StreamingState::QueuedIO) return true;
                auto& c = it->second;
                if (io_count >= config_.max_io_requests_per_frame || (io_count > 0 && io_bytes + c.byte_size > config_.max_io_bytes_per_frame)) {
                    return false;
                }
                c.state = StreamingState::ReadingIO;
                to_dispatch.push_back(IORequest {
                    .handle = h, .file_source = c.file_source, .file_offset = c.file_offset, .byte_size = c.byte_size
                });
                io_bytes += c.byte_size;
                ++io_count;
                return true;
            });
            if (!to_dispatch.empty()) {
                io_handle_.Access([&](IOWorker& worker) {
                    for (auto& req : to_dispatch) worker.pending_requests_.push_back(std::move(req));
                });
            }
        }
    }

    StreamingAssetsManager::~StreamingAssetsManager() {
        io_handle_.Cancel();
        if (fallback_tex_ != nullptr) persist_mgr_.DestroyPersistResource(fallback_tex_);
    }
}
