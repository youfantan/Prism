#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "descriptor.h"
#include "queue.h"
#include "resource.h"
#include "../io/buffer.h"
#include "../parallel/threads.h"

namespace Prism {

    class FileSource {
        HANDLE handle_ { INVALID_HANDLE_VALUE };
        uint64_t size_ {};
        std::string path_;

    public:
        explicit FileSource(const std::string& path);
        FileSource(const FileSource&) = delete;
        FileSource(FileSource&& other) noexcept;
        NO_COPY_MOVE_ASSIGNOP(FileSource);

        bool Valid() const noexcept;
        uint64_t Size() const noexcept;
        const std::string& Path() const noexcept;
        FixedByteBuffer ReadAt(BufferAllocator& alloc, uint64_t offset, uint64_t bytes) const;
        ~FileSource();
    };

    enum class StreamingState : uint8_t {
        Unloaded,
        QueuedIO,
        ReadingIO,
        ReadyToUpload,
        Uploading,
        Resident,
    };

    enum class StreamingResourceKind : uint8_t {
        Buffer,
        Texture2D,
    };

    using StreamingChunkHandle = uint64_t;
    constexpr StreamingChunkHandle kInvalidStreamingChunk = 0;

    struct StreamingBudgetConfig {
        float high_watermark { 0.85f };
        float low_watermark { 0.75f };
        uint64_t evict_grace_frames { 60 };
        uint64_t max_io_bytes_per_frame { 64 * 1024 * 1024 };
        uint32_t max_io_requests_per_frame { 16 };
    };

    struct StreamingChunkDesc {
        ResidentResourceHandle resource {};
        std::optional<BindlessHeap::Handle> bindless_slot {};
        StreamingResourceKind kind { StreamingResourceKind::Buffer };
        std::shared_ptr<FileSource> file_source {};
        uint64_t file_offset {};
        uint64_t byte_size {};
        bool pinned { false };
    };

    class StreamingAssetsManager {
        struct ChunkEntry {
            StreamingChunkHandle handle { kInvalidStreamingChunk };
            ResidentResourceHandle resource {};
            std::optional<BindlessHeap::Handle> bindless_slot {};
            StreamingResourceKind kind { StreamingResourceKind::Buffer };
            std::shared_ptr<FileSource> file_source {};
            uint64_t file_offset {};
            uint64_t byte_size {};
            uint64_t estimated_vram_bytes {};
            StreamingState state { StreamingState::Unloaded };
            uint32_t pin_count {};
            float priority {};
            uint64_t last_used_frame {};
            std::optional<FixedByteBuffer> staging_buffer {};
            std::vector<DMACopyEngine::Handle> dma_handles {};
        };

        struct IORequest {
            StreamingChunkHandle handle;
            std::shared_ptr<FileSource> file_source;
            uint64_t file_offset;
            uint64_t byte_size;
        };

        struct IOResult {
            StreamingChunkHandle handle;
            FixedByteBuffer data;
        };

        struct IOWorker {
            StreamingAssetsManager& self_;
            std::deque<IORequest> pending_requests_;

            explicit IOWorker(StreamingAssetsManager* self);
            IOWorker(const IOWorker&) = delete;
            IOWorker(IOWorker&& other) noexcept;
            NO_COPY_MOVE_ASSIGNOP(IOWorker);
            void Dispatch();
        };

        DXDevice& device_;
        PersistResourceManager& persist_mgr_;
        ResidentResourceManager& resident_mgr_;
        BindlessHeap& bindless_heap_;
        DMACopyEngine& dma_;
        WorkerGroup& wg_;
        StreamingBudgetConfig config_;
        PersistResourceHandle fallback_tex_ {};

        uint64_t next_handle_ { 1 };
        std::unordered_map<StreamingChunkHandle, ChunkEntry> chunks_;
        std::vector<StreamingChunkHandle> wanted_chunks_;
        std::vector<StreamingChunkHandle> ready_to_upload_;
        std::vector<StreamingChunkHandle> uploading_chunks_;

        std::mutex io_done_mtx_;
        std::deque<IOResult> io_done_;
        WorkerGroup::DispatchableHandle<IOWorker> io_handle_;

        void EvictChunk(ChunkEntry& chunk);
        void EvictIfNeeded(uint64_t target_free_bytes, uint64_t current_frame, bool force_ignore_grace);
        void SubmitChunkUpload(ChunkEntry& chunk);

    public:
        StreamingAssetsManager(DXDevice& device, PersistResourceManager& persist_mgr, ResidentResourceManager& resident_mgr,
            BindlessHeap& bindless_heap, DMACopyEngine& dma, WorkerGroup& wg,
            StreamingBudgetConfig config = {});
        NO_COPY_MOVE(StreamingAssetsManager);

        PersistResourceHandle GetFallbackTexture() const noexcept;
        StreamingChunkHandle RegisterChunk(const StreamingChunkDesc& desc);
        StreamingChunkHandle RegisterMemoryChunk(ResidentResourceHandle resource, std::optional<BindlessHeap::Handle> bindless_slot,
            StreamingResourceKind kind, FixedByteBuffer&& data, bool pinned = true);
        void Acquire(StreamingChunkHandle h, float priority, uint64_t current_frame);
        void Pin(StreamingChunkHandle h);
        void Unpin(StreamingChunkHandle h);
        StreamingState GetState(StreamingChunkHandle h) const;
        bool IsResident(StreamingChunkHandle h) const;
        void Update(uint64_t current_frame);
        ~StreamingAssetsManager();
    };
}
