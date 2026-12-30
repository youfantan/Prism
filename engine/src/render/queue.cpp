#include "../../include/render/queue.h"

#include <cstring>

namespace Prism
{
    GraphicsEngine::GraphicsEngine(DXDevice& device, FenceSet& fences, uint64_t initial_list_size, uint64_t max_list_size)
        : device_(device), fences_(fences), inflight_list_queue_(device, fences, initial_list_size, max_list_size) {
        const D3D12_COMMAND_QUEUE_DESC desc {
            .Type = D3D12_COMMAND_LIST_TYPE_DIRECT,
            .Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL,
            .Flags = D3D12_COMMAND_QUEUE_FLAG_NONE,
            .NodeMask = 0
        };
        DXASSERT(device_->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue_)));
        DXASSERT(queue_->SetName(L"GraphicsEngine Direct Queue"));
    }


    GraphicsEngine::Handle GraphicsEngine::Signal() {
        auto nfv = fences_.GetRenderFence().AssignAndIncrease();
        DXASSERT(queue_->Signal(fences_.GetRenderFence(), nfv));
        return nfv;
    }

    bool GraphicsEngine::IsCompleted(Handle h) const { return fences_.GetRenderFence().IsCompleted(h); }

    void GraphicsEngine::Sync(Handle h) const {
        if (h == 0 || fences_.GetRenderFence().IsCompleted(h)) return;
        Synchronizer sync(fences_.GetRenderFence());
        sync.GetFenceValue() = h;
        sync.CPUSync();
    }

    void GraphicsEngine::Flush() { Sync(Signal()); }
    ID3D12CommandQueue* GraphicsEngine::operator->() const { return queue_.Get(); }
    GraphicsEngine::operator ID3D12CommandQueue*() const { return queue_.Get(); }
    GraphicsEngine::~GraphicsEngine() { Flush(); }

    AsyncComputeEngine::AsyncComputeEngine(DXDevice& device, FenceSet& fences, uint64_t initial_list_size, uint64_t max_list_size)
        : device_(device), fences_(fences), inflight_list_queue_(device, fences, initial_list_size, max_list_size) {
        const D3D12_COMMAND_QUEUE_DESC desc {
            .Type = D3D12_COMMAND_LIST_TYPE_COMPUTE,
            .Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL,
            .Flags = D3D12_COMMAND_QUEUE_FLAG_NONE,
            .NodeMask = 0
        };
        DXASSERT(device_->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue_)));
        DXASSERT(queue_->SetName(L"AsyncComputeEngine Compute Queue"));
    }

    AsyncComputeEngine::Handle AsyncComputeEngine::Commit(UniComputeCommandTranspilerD3D12& transpiler) {
        auto& inflight_list = inflight_list_queue_.FetchList();
        transpiler.Translate(inflight_list.GetList());
        DXASSERT(inflight_list.GetList()->Close());
        auto nfv = fences_.GetComputeFence().AssignAndIncrease();
        auto [g_fv, cp_fv, cm_fv] = transpiler.SynchronizeResources<UniComputeCommandList>(nfv);
        if (g_fv > 0) DXASSERT(queue_->Wait(fences_.GetRenderFence(), g_fv));
        if (cp_fv > 0) DXASSERT(queue_->Wait(fences_.GetCopyFence(), cp_fv));
        inflight_list.FenceValue() = nfv;
        ID3D12CommandList* lists[1] = { inflight_list.GetList() };
        queue_->ExecuteCommandLists(1, lists);
        DXASSERT(queue_->Signal(fences_.GetComputeFence(), nfv));
        return nfv;
    }

    AsyncComputeEngine::Handle AsyncComputeEngine::BatchedCommit(std::deque<UniComputeCommandTranspilerD3D12>& transpilers) {
        if (transpilers.empty()) return Signal();
        auto& inflight_list = inflight_list_queue_.FetchList();
        auto* d3d_list = inflight_list.GetList();
        auto nfv = fences_.GetComputeFence().AssignAndIncrease();
        uint64_t max_g_fv = 0, max_cp_fv = 0;
        for (auto& transpiler : transpilers) {
            auto [g_fv, cp_fv, cm_fv] = transpiler.SynchronizeResources<UniComputeCommandList>(nfv);
            if (g_fv > max_g_fv) max_g_fv = g_fv;
            if (cp_fv > max_cp_fv) max_cp_fv = cp_fv;
            transpiler.Translate(d3d_list);
        }
        DXASSERT(d3d_list->Close());
        if (max_g_fv > 0) DXASSERT(queue_->Wait(fences_.GetRenderFence(), max_g_fv));
        if (max_cp_fv > 0) DXASSERT(queue_->Wait(fences_.GetCopyFence(), max_cp_fv));
        inflight_list.FenceValue() = nfv;
        ID3D12CommandList* lists[1] = { d3d_list };
        queue_->ExecuteCommandLists(1, lists);
        DXASSERT(queue_->Signal(fences_.GetComputeFence(), nfv));
        return nfv;
    }

    AsyncComputeEngine::Handle AsyncComputeEngine::Signal() {
        auto nfv = fences_.GetComputeFence().AssignAndIncrease();
        DXASSERT(queue_->Signal(fences_.GetComputeFence(), nfv));
        return nfv;
    }

    bool AsyncComputeEngine::IsCompleted(Handle h) const { return fences_.GetComputeFence().IsCompleted(h); }

    void AsyncComputeEngine::Sync(Handle h) const {
        if (h == 0 || fences_.GetComputeFence().IsCompleted(h)) return;
        Synchronizer sync(fences_.GetComputeFence());
        sync.GetFenceValue() = h;
        sync.CPUSync();
    }

    void AsyncComputeEngine::Flush() { Sync(Signal()); }
    ID3D12CommandQueue* AsyncComputeEngine::operator->() const { return queue_.Get(); }
    AsyncComputeEngine::operator ID3D12CommandQueue*() const { return queue_.Get(); }
    AsyncComputeEngine::~AsyncComputeEngine() { Flush(); }

    DMACopyEngine::CopyBufferRegionInfo DMACopyEngine::CopyBufferRegionInfo::UploadInfo(uint32_t dst_layer, uint64_t bytes, uint64_t dst_offset, uint64_t src_offset) {
        RUNTIME_ASSERT(bytes != 0 || (dst_offset == 0 && src_offset == 0));
        return { .src_offset = src_offset, .dst_offset = dst_offset, .src_layer = 0, .dst_layer = dst_layer, .bytes = bytes };
    }

    DMACopyEngine::CopyBufferRegionInfo DMACopyEngine::CopyBufferRegionInfo::CopyInfo(uint32_t src_layer, uint32_t dst_layer, uint64_t bytes, uint64_t src_offset, uint64_t dst_offset) {
        RUNTIME_ASSERT(bytes != 0 || (src_offset == 0 && dst_offset == 0));
        return { .src_offset = src_offset, .dst_offset = dst_offset, .src_layer = src_layer, .dst_layer = dst_layer, .bytes = bytes };
    }

    DMACopyEngine::CopyBufferRegionInfo DMACopyEngine::CopyBufferRegionInfo::DownloadInfo(uint32_t src_layer, uint64_t bytes, uint64_t src_offset, uint64_t dst_offset) {
        RUNTIME_ASSERT(bytes != 0 || (src_offset == 0 && dst_offset == 0));
        return { .src_offset = src_offset, .dst_offset = dst_offset, .src_layer = src_layer, .dst_layer = 0, .bytes = bytes };
    }

    bool DMACopyEngine::CopyTextureRegionInfo::HasSrcBox() const noexcept {
        return src_right != 0 || src_bottom != 0 || src_back != 0;
    }

    D3D12_BOX DMACopyEngine::CopyTextureRegionInfo::ToSrcBox() const noexcept {
        return D3D12_BOX {
            .left = src_left, .top = src_top, .front = src_front,
            .right = src_right, .bottom = src_bottom, .back = src_back
        };
    }

    DMACopyEngine::CopyTextureRegionInfo DMACopyEngine::CopyTextureRegionInfo::UploadInfo(uint32_t dst_layer, uint32_t dst_subresource,
        uint64_t buffer_offset, uint32_t dst_x, uint32_t dst_y, uint32_t dst_z) {
        return { .buffer_offset = buffer_offset, .dst_subresource = dst_subresource, .dst_x = dst_x, .dst_y = dst_y, .dst_z = dst_z, .dst_layer = dst_layer };
    }

    DMACopyEngine::CopyTextureRegionInfo DMACopyEngine::CopyTextureRegionInfo::CopyInfo(uint32_t src_layer, uint32_t dst_layer,
        uint32_t src_subresource, uint32_t dst_subresource, uint32_t dst_x, uint32_t dst_y, uint32_t dst_z,
        uint32_t src_left, uint32_t src_top, uint32_t src_front, uint32_t src_right, uint32_t src_bottom, uint32_t src_back) {
        const bool has_box = src_right != 0 || src_bottom != 0 || src_back != 0;
        RUNTIME_ASSERT(!has_box || (src_right > src_left && src_bottom > src_top && src_back > src_front));
        return {
            .src_subresource = src_subresource, .dst_subresource = dst_subresource,
            .src_left = src_left, .src_top = src_top, .src_front = src_front,
            .src_right = src_right, .src_bottom = src_bottom, .src_back = src_back,
            .dst_x = dst_x, .dst_y = dst_y, .dst_z = dst_z,
            .src_layer = src_layer, .dst_layer = dst_layer
        };
    }

    DMACopyEngine::CopyTextureRegionInfo DMACopyEngine::CopyTextureRegionInfo::DownloadInfo(uint32_t src_layer, uint32_t src_subresource,
        uint64_t buffer_offset, uint32_t src_left, uint32_t src_top, uint32_t src_front,
        uint32_t src_right, uint32_t src_bottom, uint32_t src_back) {
        const bool has_box = src_right != 0 || src_bottom != 0 || src_back != 0;
        RUNTIME_ASSERT(!has_box || (src_right > src_left && src_bottom > src_top && src_back > src_front));
        return {
            .buffer_offset = buffer_offset, .src_subresource = src_subresource,
            .src_left = src_left, .src_top = src_top, .src_front = src_front,
            .src_right = src_right, .src_bottom = src_bottom, .src_back = src_back,
            .src_layer = src_layer
        };
    }

    DMACopyEngine::UploadTask::UploadTask(Handle handle, FixedByteBuffer&& src, VirtualResourceHandle dst, std::variant<CopyBufferRegionInfo, CopyTextureRegionInfo> copy_info)
        : handle(handle), src(std::move(src)), dst(dst), copy_info(copy_info) {}
    DMACopyEngine::UploadTask::UploadTask(UploadTask&& other) noexcept
        : handle(other.handle), src(std::move(other.src)), dst(other.dst), copy_info(other.copy_info) {}

    DMACopyEngine::CopyTask::CopyTask(Handle handle, VirtualResourceHandle src, VirtualResourceHandle dst, std::variant<CopyBufferRegionInfo, CopyTextureRegionInfo> copy_info)
        : handle(handle), src(src), dst(dst), copy_info(copy_info) {}
    DMACopyEngine::CopyTask::CopyTask(CopyTask&& other) noexcept
        : handle(other.handle), src(other.src), dst(other.dst), copy_info(other.copy_info) {}

    DMACopyEngine::DownloadTask::DownloadTask(Handle handle, VirtualResourceHandle src, std::promise<FixedByteBuffer>&& promise, std::variant<CopyBufferRegionInfo, CopyTextureRegionInfo> copy_info)
        : handle(handle), src(src), promise(std::move(promise)), copy_info(copy_info) {}
    DMACopyEngine::DownloadTask::DownloadTask(DownloadTask&& other) noexcept
        : handle(other.handle), src(other.src), promise(std::move(other.promise)), copy_info(other.copy_info) {}

    DMACopyEngine::RingBuffer::RingBuffer(TopGRAMAllocator& ga, uint64_t upload_capacity, uint64_t download_capacity)
        : gram_alloc_(ga), upload_vra_(upload_capacity), download_vra_(download_capacity),
          upload_capacity_(upload_capacity), download_capacity_(download_capacity) {
        auto& device = gram_alloc_.GetDevice();
        upload_heap_ = gram_alloc_.AllocateHeap("DMACopyEngine/UploadRingBuffer", D3D12_HEAP_TYPE_UPLOAD, upload_capacity_, D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS);
        download_heap_ = gram_alloc_.AllocateHeap("DMACopyEngine/DownloadRingBuffer", D3D12_HEAP_TYPE_READBACK, download_capacity_, D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS);

        if (upload_heap_ != nullptr) {
            auto up_desc = ResourceDescHelper::Buffer(upload_capacity_);
            DXASSERT(device->CreatePlacedResource(upload_heap_, 0, &up_desc, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload_buf_)));
            DXASSERT(upload_buf_->SetName(L"DMACopyEngine/UploadRingBuffer"));
            constexpr D3D12_RANGE read_range { 0, 0 };
            DXASSERT(upload_buf_->Map(0, &read_range, reinterpret_cast<void**>(&upload_mapping_)));
            upload_vres_ = std::make_unique<VirtualResource>("DMACopyEngine/UploadRingBuffer", up_desc,
                ResourceLifetimeType::PERSIST, ResourceMemoryType::HOSTED_UPLOAD, 1, UniResourceStates::COMMON,
                std::vector<ID3D12Resource*> { upload_buf_ });
        }
        if (download_heap_ != nullptr) {
            auto dl_desc = ResourceDescHelper::Buffer(download_capacity_);
            DXASSERT(device->CreatePlacedResource(download_heap_, 0, &dl_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&download_buf_)));
            DXASSERT(download_buf_->SetName(L"DMACopyEngine/DownloadRingBuffer"));
            DXASSERT(download_buf_->Map(0, nullptr, reinterpret_cast<void**>(&download_mapping_)));
            download_vres_ = std::make_unique<VirtualResource>("DMACopyEngine/DownloadRingBuffer", dl_desc,
                ResourceLifetimeType::PERSIST, ResourceMemoryType::HOSTED_READBACK, 1, UniResourceStates::COPY_DESTINATION,
                std::vector<ID3D12Resource*> { download_buf_ });
        }
    }

    DMACopyEngine::RingBuffer::RingBuffer(RingBuffer&& other) noexcept
        : gram_alloc_(other.gram_alloc_), upload_vra_(std::move(other.upload_vra_)), download_vra_(std::move(other.download_vra_)),
          upload_capacity_(other.upload_capacity_), download_capacity_(other.download_capacity_),
          upload_heap_(std::exchange(other.upload_heap_, nullptr)), download_heap_(std::exchange(other.download_heap_, nullptr)),
          upload_buf_(std::exchange(other.upload_buf_, nullptr)), download_buf_(std::exchange(other.download_buf_, nullptr)),
          upload_mapping_(std::exchange(other.upload_mapping_, nullptr)), download_mapping_(std::exchange(other.download_mapping_, nullptr)),
          upload_vres_(std::move(other.upload_vres_)), download_vres_(std::move(other.download_vres_)) {}

    std::optional<DMACopyEngine::RingBuffer::AllocInfo> DMACopyEngine::RingBuffer::TryAssignUpload(uint64_t size) {
        if (size > upload_capacity_) LFATAL("DMACopyEngine UploadRingBuffer request ({} bytes) exceeds capacity ({} bytes)", size, upload_capacity_);
        auto ai = upload_vra_.Allocate(512, size);
        if (!ai.Valid()) return std::nullopt;
        return ai;
    }

    std::optional<DMACopyEngine::RingBuffer::AllocInfo> DMACopyEngine::RingBuffer::TryAssignDownload(uint64_t size) {
        if (size > download_capacity_) LFATAL("DMACopyEngine DownloadRingBuffer request ({} bytes) exceeds capacity ({} bytes)", size, download_capacity_);
        auto ai = download_vra_.Allocate(512, size);
        if (!ai.Valid()) return std::nullopt;
        return ai;
    }

    void DMACopyEngine::RingBuffer::ReleaseUpload(const AllocInfo& ai) { upload_vra_.Reclaim(ai); }
    void DMACopyEngine::RingBuffer::ReleaseDownload(const AllocInfo& ai) { download_vra_.Reclaim(ai); }
    uint64_t DMACopyEngine::RingBuffer::UploadCapacity() const { return upload_capacity_; }
    uint64_t DMACopyEngine::RingBuffer::UploadAvailable() const { return upload_vra_.Available(); }
    uint8_t* DMACopyEngine::RingBuffer::GetUploadMapped() const { return upload_mapping_; }
    uint8_t* DMACopyEngine::RingBuffer::GetDownloadMapped() const { return download_mapping_; }
    VirtualResourceHandle DMACopyEngine::RingBuffer::GetUploadResource() const { return upload_vres_.get(); }
    VirtualResourceHandle DMACopyEngine::RingBuffer::GetDownloadResource() const { return download_vres_.get(); }

    DMACopyEngine::RingBuffer::~RingBuffer() {
        if (upload_buf_ != nullptr) upload_buf_->Release();
        if (download_buf_ != nullptr) download_buf_->Release();
        if (upload_heap_ != nullptr) gram_alloc_.ReclaimHeap(upload_heap_);
        if (download_heap_ != nullptr) gram_alloc_.ReclaimHeap(download_heap_);
    }

    DMACopyEngine::CopyWorker::CopyWorker(DMACopyEngine* self)
        : self_(*self),
          ring_buffer_(self_.ga_, self_.upload_ringbuffer_size_, self_.download_ringbuffer_size_),
          inflight_lists_(self_.device_, self_.fences_, self_.initial_list_size_, self_.max_list_size_) {
        D3D12_COMMAND_QUEUE_DESC desc {
            .Type = D3D12_COMMAND_LIST_TYPE_COPY,
            .Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL,
            .Flags = D3D12_COMMAND_QUEUE_FLAG_NONE,
            .NodeMask = 0
        };
        DXASSERT(self_.device_->CreateCommandQueue(&desc, IID_PPV_ARGS(&copy_queue_)));
        DXASSERT(copy_queue_->SetName(L"DMACopyEngine Copy Queue"));
    }

    DMACopyEngine::CopyWorker::CopyWorker(CopyWorker&& other) noexcept
        : self_(other.self_), copy_queue_(std::move(other.copy_queue_)),
          ring_buffer_(std::move(other.ring_buffer_)), inflight_lists_(std::move(other.inflight_lists_)),
          inflight_uploads_(std::move(other.inflight_uploads_)), inflight_downloads_(std::move(other.inflight_downloads_)),
          local_upload_(std::move(other.local_upload_)), local_copy_(std::move(other.local_copy_)),
          local_download_(std::move(other.local_download_)) {}

    void DMACopyEngine::CopyWorker::ReclaimCompleted() {
        const auto& copy_fence = self_.fences_.GetCopyFence();
        while (!inflight_uploads_.empty() && copy_fence.IsCompleted(inflight_uploads_.front().fence_value)) {
            ring_buffer_.ReleaseUpload(inflight_uploads_.front().alloc);
            inflight_uploads_.pop_front();
        }
        while (!inflight_downloads_.empty() && copy_fence.IsCompleted(inflight_downloads_.front().fence_value)) {
            auto dl = std::move(inflight_downloads_.front());
            inflight_downloads_.pop_front();
            FixedByteBuffer out(self_.buf_alloc_, dl.byte_size);
            const uint8_t* src_ptr = ring_buffer_.GetDownloadMapped() + dl.alloc.offset;
            if (!dl.is_texture || dl.row_pitch == dl.row_size_bytes) {
                std::memcpy(out.Data(), src_ptr, dl.byte_size);
            } else {
                for (UINT row = 0; row < dl.num_rows; ++row) {
                    std::memcpy(out.Data() + row * dl.row_size_bytes, src_ptr + row * dl.row_pitch, dl.row_size_bytes);
                }
            }
            ring_buffer_.ReleaseDownload(dl.alloc);
            dl.promise.set_value(std::move(out));
        }
    }

    void DMACopyEngine::CopyWorker::Flush() {
        auto has_pending = [&] {
            if (!local_upload_.empty() || !local_copy_.empty() || !local_download_.empty()) return true;
            std::lock_guard lock(self_.mtx_);
            return !self_.upload_tasks_.empty() || !self_.copy_tasks_.empty() || !self_.download_tasks_.empty();
        };
        auto& copy_fence = self_.fences_.GetCopyFence();
        do {
            Dispatch();
            const uint64_t fv = copy_fence.AssignAndIncrease();
            DXASSERT(copy_queue_->Signal(copy_fence, fv));
            Synchronizer sync(copy_fence);
            sync.GetFenceValue() = fv;
            sync.CPUSync();
            ReclaimCompleted();
        } while (has_pending());
    }

    void DMACopyEngine::CopyWorker::Dispatch() {
        ReclaimCompleted();
        {
            std::lock_guard lock(self_.mtx_);
            for (auto& t : self_.upload_tasks_) local_upload_.emplace_back(std::move(t));
            for (auto& t : self_.copy_tasks_) local_copy_.emplace_back(std::move(t));
            for (auto& t : self_.download_tasks_) local_download_.emplace_back(std::move(t));
            self_.upload_tasks_.clear();
            self_.copy_tasks_.clear();
            self_.download_tasks_.clear();
        }
        if (local_upload_.empty() && local_copy_.empty() && local_download_.empty()) return;

        UniCopyCommandList cmdlist(self_.buf_alloc_, self_.rctx_);
        std::vector<Handle> submitted_handles;
        std::vector<RingBuffer::AllocInfo> batch_uploads;
        std::vector<InflightDownload> batch_downloads;

        size_t uploaded_count = 0;
        for (; uploaded_count < local_upload_.size(); ++uploaded_count) {
            auto& t = local_upload_[uploaded_count];
            bool packed = false;
            std::visit([&]<typename InfoT>(const InfoT& info) {
                if constexpr (std::is_same_v<InfoT, CopyBufferRegionInfo>) {
                    const uint64_t bytes = info.bytes ? info.bytes : (t.src.GetReadLimit() - info.src_offset);
                    auto alloc_opt = ring_buffer_.TryAssignUpload(bytes);
                    if (!alloc_opt.has_value()) return;
                    auto alloc = *alloc_opt;
                    std::memcpy(ring_buffer_.GetUploadMapped() + alloc.offset, t.src.Data() + info.src_offset, bytes);
                    cmdlist.CopyBuffer(UniBufferCopyRegion {
                        .src = ring_buffer_.GetUploadResource(), .dst = t.dst,
                        .src_offset = alloc.offset, .dst_offset = info.dst_offset,
                        .size = bytes, .src_layer = 0, .dst_layer = info.dst_layer
                    });
                    batch_uploads.push_back(alloc);
                    packed = true;
                } else {
                    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint {};
                    UINT num_rows = 0;
                    UINT64 row_size_bytes = 0, total_bytes = 0;
                    self_.device_->GetCopyableFootprints(&t.dst->desc, info.dst_subresource, 1, 0, &footprint, &num_rows, &row_size_bytes, &total_bytes);
                    auto alloc_opt = ring_buffer_.TryAssignUpload(total_bytes);
                    if (!alloc_opt.has_value()) return;
                    auto alloc = *alloc_opt;
                    const uint8_t* src_ptr = t.src.Data() + info.buffer_offset;
                    uint8_t* dst_ptr = ring_buffer_.GetUploadMapped() + alloc.offset;
                    if (footprint.Footprint.RowPitch == row_size_bytes) {
                        std::memcpy(dst_ptr, src_ptr, total_bytes);
                    } else {
                        for (UINT row = 0; row < num_rows; ++row) {
                            std::memcpy(dst_ptr + row * footprint.Footprint.RowPitch, src_ptr + row * row_size_bytes, row_size_bytes);
                        }
                    }
                    cmdlist.CopyTexture(UniTextureCopyRegion {
                        .src = ring_buffer_.GetUploadResource(), .dst = t.dst,
                        .buffer_offset = alloc.offset, .src_subresource = 0, .dst_subresource = info.dst_subresource,
                        .dst_x = info.dst_x, .dst_y = info.dst_y, .dst_z = info.dst_z,
                        .src_layer = 0, .dst_layer = info.dst_layer
                    });
                    batch_uploads.push_back(alloc);
                    packed = true;
                }
            }, t.copy_info);
            if (!packed) break;
            submitted_handles.push_back(t.handle);
        }

        size_t copy_count = 0;
        for (; copy_count < local_copy_.size(); ++copy_count) {
            auto& t = local_copy_[copy_count];
            std::visit([&]<typename InfoT>(const InfoT& info) {
                if constexpr (std::is_same_v<InfoT, CopyBufferRegionInfo>) {
                    cmdlist.CopyBuffer(UniBufferCopyRegion {
                        .src = t.src, .dst = t.dst,
                        .src_offset = info.src_offset, .dst_offset = info.dst_offset,
                        .size = info.bytes, .src_layer = info.src_layer, .dst_layer = info.dst_layer
                    });
                } else {
                    cmdlist.CopyTexture(UniTextureCopyRegion {
                        .src = t.src, .dst = t.dst,
                        .src_subresource = info.src_subresource, .dst_subresource = info.dst_subresource,
                        .src_left = info.src_left, .src_top = info.src_top, .src_front = info.src_front,
                        .src_right = info.src_right, .src_bottom = info.src_bottom, .src_back = info.src_back,
                        .dst_x = info.dst_x, .dst_y = info.dst_y, .dst_z = info.dst_z,
                        .src_layer = info.src_layer, .dst_layer = info.dst_layer
                    });
                }
            }, t.copy_info);
            submitted_handles.push_back(t.handle);
        }

        size_t downloaded_count = 0;
        for (; downloaded_count < local_download_.size(); ++downloaded_count) {
            auto& t = local_download_[downloaded_count];
            bool packed = false;
            std::visit([&]<typename InfoT>(const InfoT& info) {
                if constexpr (std::is_same_v<InfoT, CopyBufferRegionInfo>) {
                    const uint64_t bytes = info.bytes ? info.bytes : (t.src->desc.Width - info.src_offset);
                    auto alloc_opt = ring_buffer_.TryAssignDownload(bytes);
                    if (!alloc_opt.has_value()) return;
                    auto alloc = *alloc_opt;
                    cmdlist.CopyBuffer(UniBufferCopyRegion {
                        .src = t.src, .dst = ring_buffer_.GetDownloadResource(),
                        .src_offset = info.src_offset, .dst_offset = alloc.offset,
                        .size = bytes, .src_layer = info.src_layer, .dst_layer = 0
                    });
                    batch_downloads.push_back(InflightDownload {
                        .alloc = alloc, .promise = std::move(t.promise), .fence_value = 0, .is_texture = false, .byte_size = bytes
                    });
                    packed = true;
                } else {
                    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint {};
                    UINT num_rows = 0;
                    UINT64 row_size_bytes = 0, total_bytes = 0;
                    self_.device_->GetCopyableFootprints(&t.src->desc, info.src_subresource, 1, 0, &footprint, &num_rows, &row_size_bytes, &total_bytes);
                    auto alloc_opt = ring_buffer_.TryAssignDownload(total_bytes);
                    if (!alloc_opt.has_value()) return;
                    auto alloc = *alloc_opt;
                    cmdlist.CopyTexture(UniTextureCopyRegion {
                        .src = t.src, .dst = ring_buffer_.GetDownloadResource(),
                        .buffer_offset = alloc.offset, .src_subresource = info.src_subresource, .dst_subresource = 0,
                        .src_left = info.src_left, .src_top = info.src_top, .src_front = info.src_front,
                        .src_right = info.src_right, .src_bottom = info.src_bottom, .src_back = info.src_back,
                        .src_layer = info.src_layer, .dst_layer = 0
                    });
                    batch_downloads.push_back(InflightDownload {
                        .alloc = alloc, .promise = std::move(t.promise), .fence_value = 0, .is_texture = true,
                        .byte_size = num_rows * row_size_bytes, .num_rows = num_rows,
                        .row_size_bytes = row_size_bytes, .row_pitch = footprint.Footprint.RowPitch
                    });
                    packed = true;
                }
            }, t.copy_info);
            if (!packed) break;
            submitted_handles.push_back(t.handle);
        }

        const bool has_work = uploaded_count > 0 || !local_copy_.empty() || downloaded_count > 0;
        FORI(uploaded_count) local_upload_.pop_front();
        FORI(copy_count) local_copy_.pop_front();
        FORI(downloaded_count) local_download_.pop_front();
        if (!has_work) return;

        cmdlist.Close();
        auto& inflight_list = inflight_lists_.FetchList();
        UniCopyCommandTranspilerD3D12 transpiler(cmdlist, self_.rctx_);
        transpiler.Translate(inflight_list.GetList());
        DXASSERT(inflight_list.GetList()->Close());

        auto& copy_fence = self_.fences_.GetCopyFence();
        const uint64_t nfv = copy_fence.AssignAndIncrease();
        auto [g_fv, cp_fv, cm_fv] = transpiler.SynchronizeResources<UniCopyCommandList>(nfv);
        if (g_fv > 0) DXASSERT(copy_queue_->Wait(self_.fences_.GetRenderFence(), g_fv));
        if (cm_fv > 0) DXASSERT(copy_queue_->Wait(self_.fences_.GetComputeFence(), cm_fv));

        inflight_list.FenceValue() = nfv;
        ID3D12CommandList* lists[1] = { inflight_list.GetList() };
        copy_queue_->ExecuteCommandLists(1, lists);
        DXASSERT(copy_queue_->Signal(copy_fence, nfv));

        for (const auto& ai : batch_uploads) inflight_uploads_.push_back({ .alloc = ai, .fence_value = nfv });
        for (auto& dl : batch_downloads) {
            dl.fence_value = nfv;
            inflight_downloads_.push_back(std::move(dl));
        }
        if (!submitted_handles.empty()) {
            {
                std::lock_guard lock(self_.status_mtx_);
                for (Handle h : submitted_handles) self_.task_status_[h] = { .submitted = true, .fence_value = nfv };
            }
            self_.status_cv_.notify_all();
        }
    }

    DMACopyEngine::Handle DMACopyEngine::AllocTaskHandle() {
        std::lock_guard lock(status_mtx_);
        const Handle h = next_handle_++;
        task_status_.emplace(h, TaskStatus {});
        return h;
    }

    DMACopyEngine::DMACopyEngine(DXDevice& device, TopGRAMAllocator& ga, FenceSet& fences, FrameContext& rctx,
        WorkerGroup& wg, uint64_t tlsf_alloc_size, uint64_t initial_list_size, uint64_t max_list_size,
        uint64_t upload_ringbuffer_size, uint64_t download_ringbuffer_size)
        : device_(device), ga_(ga), fences_(fences), rctx_(rctx), wg_(wg),
          tlsf_ram_alloc_(TLSFAllocatorProfile { .Total = tlsf_alloc_size }),
          buf_alloc_(tlsf_ram_alloc_),
          initial_list_size_(initial_list_size), max_list_size_(max_list_size),
          upload_ringbuffer_size_(upload_ringbuffer_size), download_ringbuffer_size_(download_ringbuffer_size),
          worker_handle_(wg_.Add(CopyWorker(this))) {}

    BufferAllocator& DMACopyEngine::GetBufferAllocator() noexcept { return buf_alloc_; }

    DMACopyEngine::Handle DMACopyEngine::UploadBuffer(FixedByteBuffer&& src, VirtualResourceHandle dst, const CopyBufferRegionInfo& info) {
#ifndef NDEBUG
        RUNTIME_ASSERT(&src.GetAllocator() == &buf_alloc_);
#endif
        const Handle h = AllocTaskHandle();
        std::lock_guard lock(mtx_);
        upload_tasks_.emplace_back(h, std::move(src), dst, info);
        return h;
    }

    DMACopyEngine::Handle DMACopyEngine::UploadTexture(FixedByteBuffer&& src, VirtualResourceHandle dst, const CopyTextureRegionInfo& info) {
#ifndef NDEBUG
        RUNTIME_ASSERT(&src.GetAllocator() == &buf_alloc_);
#endif
        const Handle h = AllocTaskHandle();
        std::lock_guard lock(mtx_);
        upload_tasks_.emplace_back(h, std::move(src), dst, info);
        return h;
    }

    DMACopyEngine::Handle DMACopyEngine::CopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst, const CopyBufferRegionInfo& info) {
        const Handle h = AllocTaskHandle();
        std::lock_guard lock(mtx_);
        copy_tasks_.emplace_back(h, src, dst, info);
        return h;
    }

    DMACopyEngine::Handle DMACopyEngine::CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst, const CopyTextureRegionInfo& info) {
        const Handle h = AllocTaskHandle();
        std::lock_guard lock(mtx_);
        copy_tasks_.emplace_back(h, src, dst, info);
        return h;
    }

    std::tuple<DMACopyEngine::Handle, std::future<FixedByteBuffer>> DMACopyEngine::DownloadBuffer(VirtualResourceHandle src, const CopyBufferRegionInfo& info) {
        std::promise<FixedByteBuffer> promise;
        const Handle h = AllocTaskHandle();
        auto future = promise.get_future();
        std::lock_guard lock(mtx_);
        download_tasks_.emplace_back(h, src, std::move(promise), info);
        return { h, std::move(future) };
    }

    std::tuple<DMACopyEngine::Handle, std::future<FixedByteBuffer>> DMACopyEngine::DownloadTexture(VirtualResourceHandle src, const CopyTextureRegionInfo& info) {
        std::promise<FixedByteBuffer> promise;
        const Handle h = AllocTaskHandle();
        auto future = promise.get_future();
        std::lock_guard lock(mtx_);
        download_tasks_.emplace_back(h, src, std::move(promise), info);
        return { h, std::move(future) };
    }

    bool DMACopyEngine::IsCompleted(Handle h) {
        std::lock_guard lock(status_mtx_);
        auto it = task_status_.find(h);
        if (it == task_status_.end()) return true;
        if (!it->second.submitted) return false;
        if (fences_.GetCopyFence().IsCompleted(it->second.fence_value)) {
            task_status_.erase(it);
            return true;
        }
        return false;
    }

    void DMACopyEngine::Sync(Handle h) {
        uint64_t fv = 0;
        {
            std::unique_lock lock(status_mtx_);
            status_cv_.wait(lock, [&] {
                auto it = task_status_.find(h);
                return it == task_status_.end() || it->second.submitted;
            });
            auto it = task_status_.find(h);
            if (it == task_status_.end()) return;
            fv = it->second.fence_value;
            task_status_.erase(it);
        }
        auto& copy_fence = fences_.GetCopyFence();
        if (!copy_fence.IsCompleted(fv)) {
            Synchronizer sync(copy_fence);
            sync.GetFenceValue() = fv;
            sync.CPUSync();
        }
    }

    void DMACopyEngine::Flush() {
        worker_handle_.Access([](CopyWorker& worker) {
            worker.Flush();
        });
    }

    uint64_t DMACopyEngine::GetUploadRingBufferCapacity() const noexcept { return upload_ringbuffer_size_; }

    DMACopyEngine::~DMACopyEngine() {
        Flush();
        worker_handle_.Cancel();
    }
}
