#pragma once

#include <condition_variable>
#include <deque>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "sync.h"
#include "../base.h"
#include "../io/gram_alloc.h"
#include "../unicmd/compute_cmd_transpiler_d3d12.h"
#include "../unicmd/copy_cmd_transpiler_d3d12.h"
#include "../unicmd/graphics_cmd_transpiler_d3d12.h"
#include "../unicmd/unicmds.h"
#include "../unicmd/unicmd_types_transpiler_d3d12.h"

namespace Prism
{
    template<typename D3DListType, D3D12_COMMAND_LIST_TYPE Type, bool Sync>
    class InflightListQueue {
        DXDevice& device_;
        FenceSet& fences_;
        Fence* ref_fence_ = [&]() {
            if constexpr (Type == D3D12_COMMAND_LIST_TYPE_DIRECT) return &fences_.GetRenderFence();
            else if constexpr (Type == D3D12_COMMAND_LIST_TYPE_COPY) return &fences_.GetCopyFence();
            else if constexpr (Type == D3D12_COMMAND_LIST_TYPE_COMPUTE) return &fences_.GetComputeFence();
        }();
        uint64_t initial_size_;
        uint64_t max_size_;
        std::mutex mtx_;

        struct DummyLock {};

        auto Guard() {
            if constexpr (Sync) return std::unique_lock<std::mutex>(mtx_);
            else return DummyLock {};
        }

    public:
        struct InflightList {
            Fence* ref_fence_ {};
            D3DListType* list {};
            ID3D12CommandAllocator* alloc {};
            uint64_t fence_value {};

            InflightList(DXDevice& device, Fence* ref_fence) : ref_fence_(ref_fence) {
                DXASSERT(device->CreateCommandAllocator(Type, IID_PPV_ARGS(&alloc)));
                DXASSERT(device->CreateCommandList(0, Type, alloc, nullptr, IID_PPV_ARGS(&list)));
                DXASSERT(list->Close());
            }
            InflightList(const InflightList&) = delete;
            InflightList(InflightList&& other) noexcept
                : ref_fence_(other.ref_fence_),
                  list(std::exchange(other.list, nullptr)),
                  alloc(std::exchange(other.alloc, nullptr)),
                  fence_value(std::exchange(other.fence_value, 0)) {}
            NO_COPY_MOVE_ASSIGNOP(InflightList);

            D3DListType* GetList() { return list; }
            ID3D12CommandAllocator* GetAllocator() { return alloc; }

            void Reset() {
                DXASSERT(alloc->Reset());
                DXASSERT(list->Reset(alloc, nullptr));
            }

            uint64_t& FenceValue() { return fence_value; }

            ~InflightList() {
                if (alloc != nullptr) {
                    if (fence_value > 0 && !ref_fence_->IsCompleted(fence_value)) {
                        Synchronizer sync(*ref_fence_);
                        sync.GetFenceValue() = fence_value;
                        sync.CPUSync();
                    }
                    if (list != nullptr) list->Release();
                    alloc->Release();
                }
            }
        };

    private:
        std::deque<InflightList> inf_lists_;

    public:
        InflightListQueue(DXDevice& device, FenceSet& fences, uint64_t initial_size, uint64_t max_size)
            : device_(device), fences_(fences), initial_size_(initial_size), max_size_(max_size) {
            RUNTIME_ASSERT(max_size_ > 0 && initial_size_ <= max_size_);
            FORI(initial_size_) inf_lists_.emplace_back(device_, ref_fence_);
        }
        InflightListQueue(const InflightListQueue&) = delete;
        InflightListQueue(InflightListQueue&& other) noexcept
            : device_(other.device_), fences_(other.fences_), initial_size_(other.initial_size_), max_size_(other.max_size_),
              inf_lists_(std::move(other.inf_lists_)) {}
        NO_COPY_MOVE_ASSIGNOP(InflightListQueue);

        InflightList& FetchList() {
            auto lock = Guard();
            if (!inf_lists_.empty() && ref_fence_->IsCompleted(inf_lists_.front().fence_value)) {
                InflightList moved(std::move(inf_lists_.front()));
                inf_lists_.pop_front();
                auto& selected = inf_lists_.emplace_back(std::move(moved));
                selected.Reset();
                return selected;
            }
            if (inf_lists_.size() < max_size_) {
                auto& created = inf_lists_.emplace_back(device_, ref_fence_);
                created.Reset();
                return created;
            }
            InflightList oldest(std::move(inf_lists_.front()));
            inf_lists_.pop_front();
            Synchronizer sync(*ref_fence_);
            sync.GetFenceValue() = oldest.fence_value;
            sync.CPUSync();
            auto& selected = inf_lists_.emplace_back(std::move(oldest));
            selected.Reset();
            return selected;
        }

        uint64_t Size() const { return inf_lists_.size(); }
        Fence& GetReferenceFence() { return *ref_fence_; }
    };

    class GraphicsEngine {
        DXDevice& device_;
        FenceSet& fences_;
        ComPtr<ID3D12CommandQueue> queue_;
        InflightListQueue<ID3D12GraphicsCommandList4, D3D12_COMMAND_LIST_TYPE_DIRECT, false> inflight_list_queue_;
    public:
        using Handle = uint64_t;
        using TranspilerVariant = std::variant<UniGraphicsCommandTranspilerD3D12, UniComputeCommandTranspilerD3D12>;

        GraphicsEngine(DXDevice& device, FenceSet& fences, uint64_t initial_list_size, uint64_t max_list_size);
        NO_COPY_MOVE(GraphicsEngine);

        template<typename Transpiler>
        requires(std::is_same_v<Transpiler, UniGraphicsCommandTranspilerD3D12> || std::is_same_v<Transpiler, UniComputeCommandTranspilerD3D12>)
        Handle Commit(Transpiler& transpiler) {
            auto& inflight_list = inflight_list_queue_.FetchList();
            transpiler.Translate(inflight_list.GetList());
            DXASSERT(inflight_list.GetList()->Close());
            auto nfv = fences_.GetRenderFence().AssignAndIncrease();
            auto [g_fv, cp_fv, cm_fv] = transpiler.template SynchronizeResources<UniGraphicsCommandList>(nfv);
            if (cp_fv > 0) DXASSERT(queue_->Wait(fences_.GetCopyFence(), cp_fv));
            if (cm_fv > 0) DXASSERT(queue_->Wait(fences_.GetComputeFence(), cm_fv));
            inflight_list.FenceValue() = nfv;
            ID3D12CommandList* lists[1] = { inflight_list.GetList() };
            queue_->ExecuteCommandLists(1, lists);
            DXASSERT(queue_->Signal(fences_.GetRenderFence(), nfv));
            return nfv;
        }

        template<typename Transpiler>
        requires(std::is_same_v<Transpiler, TranspilerVariant> ||
                 std::is_same_v<Transpiler, UniGraphicsCommandTranspilerD3D12> ||
                 std::is_same_v<Transpiler, UniComputeCommandTranspilerD3D12>)
        Handle BatchedCommit(std::deque<Transpiler>& transpilers) {
            if (transpilers.empty()) return Signal();
            auto& inflight_list = inflight_list_queue_.FetchList();
            auto* d3d_list = inflight_list.GetList();
            auto nfv = fences_.GetRenderFence().AssignAndIncrease();
            uint64_t max_cp_fv = 0, max_cm_fv = 0;
            auto run = [&](auto& transpiler) {
                auto [g_fv, cp_fv, cm_fv] = transpiler.template SynchronizeResources<UniGraphicsCommandList>(nfv);
                if (cp_fv > max_cp_fv) max_cp_fv = cp_fv;
                if (cm_fv > max_cm_fv) max_cm_fv = cm_fv;
                transpiler.Translate(d3d_list);
            };
            for (auto& tv : transpilers) {
                if constexpr (std::is_same_v<Transpiler, TranspilerVariant>) std::visit(run, tv);
                else run(tv);
            }
            DXASSERT(d3d_list->Close());
            if (max_cp_fv > 0) DXASSERT(queue_->Wait(fences_.GetCopyFence(), max_cp_fv));
            if (max_cm_fv > 0) DXASSERT(queue_->Wait(fences_.GetComputeFence(), max_cm_fv));
            inflight_list.FenceValue() = nfv;
            ID3D12CommandList* lists[1] = { d3d_list };
            queue_->ExecuteCommandLists(1, lists);
            DXASSERT(queue_->Signal(fences_.GetRenderFence(), nfv));
            return nfv;
        }
        Handle Signal();
        bool IsCompleted(Handle h) const;
        void Sync(Handle h) const;
        void Flush();
        ID3D12CommandQueue* operator->() const;
        operator ID3D12CommandQueue*() const;
        ~GraphicsEngine();
    };

    class AsyncComputeEngine {
        DXDevice& device_;
        FenceSet& fences_;
        ComPtr<ID3D12CommandQueue> queue_;
        InflightListQueue<ID3D12GraphicsCommandList4, D3D12_COMMAND_LIST_TYPE_COMPUTE, false> inflight_list_queue_;
    public:
        using Handle = uint64_t;

        AsyncComputeEngine(DXDevice& device, FenceSet& fences, uint64_t initial_list_size, uint64_t max_list_size);
        NO_COPY_MOVE(AsyncComputeEngine);

        Handle Commit(UniComputeCommandTranspilerD3D12& transpiler);
        Handle BatchedCommit(std::deque<UniComputeCommandTranspilerD3D12>& transpilers);
        Handle Signal();
        bool IsCompleted(Handle h) const;
        void Sync(Handle h) const;
        void Flush();
        ID3D12CommandQueue* operator->() const;
        operator ID3D12CommandQueue*() const;
        ~AsyncComputeEngine();
    };

    class DMACopyEngine {
    public:
        struct CopyBufferRegionInfo {
            uint64_t src_offset {};
            uint64_t dst_offset {};
            uint32_t src_layer {};
            uint32_t dst_layer {};
            uint64_t bytes {};

            static CopyBufferRegionInfo UploadInfo(uint32_t dst_layer = 0, uint64_t bytes = 0, uint64_t dst_offset = 0, uint64_t src_offset = 0);
            static CopyBufferRegionInfo CopyInfo(uint32_t src_layer = 0, uint32_t dst_layer = 0, uint64_t bytes = 0, uint64_t src_offset = 0, uint64_t dst_offset = 0);
            static CopyBufferRegionInfo DownloadInfo(uint32_t src_layer = 0, uint64_t bytes = 0, uint64_t src_offset = 0, uint64_t dst_offset = 0);
        };

        struct CopyTextureRegionInfo {
            uint64_t buffer_offset {};
            uint32_t src_subresource {};
            uint32_t dst_subresource {};
            uint32_t src_left {};
            uint32_t src_top {};
            uint32_t src_front {};
            uint32_t src_right {};
            uint32_t src_bottom {};
            uint32_t src_back {};
            uint32_t dst_x {};
            uint32_t dst_y {};
            uint32_t dst_z {};
            uint32_t src_layer {};
            uint32_t dst_layer {};

            bool HasSrcBox() const noexcept;
            D3D12_BOX ToSrcBox() const noexcept;
            static CopyTextureRegionInfo UploadInfo(uint32_t dst_layer = 0, uint32_t dst_subresource = 0,
                uint64_t buffer_offset = 0, uint32_t dst_x = 0, uint32_t dst_y = 0, uint32_t dst_z = 0);
            static CopyTextureRegionInfo CopyInfo(uint32_t src_layer = 0, uint32_t dst_layer = 0,
                uint32_t src_subresource = 0, uint32_t dst_subresource = 0,
                uint32_t dst_x = 0, uint32_t dst_y = 0, uint32_t dst_z = 0,
                uint32_t src_left = 0, uint32_t src_top = 0, uint32_t src_front = 0,
                uint32_t src_right = 0, uint32_t src_bottom = 0, uint32_t src_back = 0);
            static CopyTextureRegionInfo DownloadInfo(uint32_t src_layer = 0, uint32_t src_subresource = 0,
                uint64_t buffer_offset = 0,
                uint32_t src_left = 0, uint32_t src_top = 0, uint32_t src_front = 0,
                uint32_t src_right = 0, uint32_t src_bottom = 0, uint32_t src_back = 0);
        };

        using Handle = uint64_t;

    private:
        DXDevice& device_;
        TopGRAMAllocator& ga_;
        FenceSet& fences_;
        FrameContext& rctx_;
        WorkerGroup& wg_;
        TLSFRAMAllocator<HeapAllocator> tlsf_ram_alloc_;
        LockedBufferAllocatorAdapter<TLSFRAMAllocator<HeapAllocator>> buf_alloc_;
        uint64_t initial_list_size_;
        uint64_t max_list_size_;
        uint64_t upload_ringbuffer_size_;
        uint64_t download_ringbuffer_size_;

        struct UploadTask {
            Handle handle {};
            FixedByteBuffer src;
            VirtualResourceHandle dst;
            std::variant<CopyBufferRegionInfo, CopyTextureRegionInfo> copy_info;

            UploadTask(Handle handle, FixedByteBuffer&& src, VirtualResourceHandle dst, std::variant<CopyBufferRegionInfo, CopyTextureRegionInfo> copy_info);
            UploadTask(const UploadTask&) = delete;
            UploadTask(UploadTask&& other) noexcept;
            NO_COPY_MOVE_ASSIGNOP(UploadTask);
        };

        struct CopyTask {
            Handle handle {};
            VirtualResourceHandle src;
            VirtualResourceHandle dst;
            std::variant<CopyBufferRegionInfo, CopyTextureRegionInfo> copy_info;

            CopyTask(Handle handle, VirtualResourceHandle src, VirtualResourceHandle dst, std::variant<CopyBufferRegionInfo, CopyTextureRegionInfo> copy_info);
            CopyTask(const CopyTask&) = delete;
            CopyTask(CopyTask&& other) noexcept;
            NO_COPY_MOVE_ASSIGNOP(CopyTask);
        };

        struct DownloadTask {
            Handle handle {};
            VirtualResourceHandle src;
            std::promise<FixedByteBuffer> promise;
            std::variant<CopyBufferRegionInfo, CopyTextureRegionInfo> copy_info;

            DownloadTask(Handle handle, VirtualResourceHandle src, std::promise<FixedByteBuffer>&& promise, std::variant<CopyBufferRegionInfo, CopyTextureRegionInfo> copy_info);
            DownloadTask(const DownloadTask&) = delete;
            DownloadTask(DownloadTask&& other) noexcept;
            NO_COPY_MOVE_ASSIGNOP(DownloadTask);
        };

        struct TaskStatus {
            bool submitted { false };
            uint64_t fence_value { 0 };
        };

        std::mutex mtx_;
        std::vector<UploadTask> upload_tasks_;
        std::vector<CopyTask> copy_tasks_;
        std::vector<DownloadTask> download_tasks_;

        std::mutex status_mtx_;
        std::condition_variable status_cv_;
        uint64_t next_handle_ { 1 };
        std::unordered_map<Handle, TaskStatus> task_status_;

        struct RingBuffer {
            TopGRAMAllocator& gram_alloc_;
            VirtualRingBufferAllocator upload_vra_;
            VirtualRingBufferAllocator download_vra_;
            uint64_t upload_capacity_;
            uint64_t download_capacity_;
            ID3D12Heap* upload_heap_ {};
            ID3D12Heap* download_heap_ {};
            ID3D12Resource* upload_buf_ {};
            ID3D12Resource* download_buf_ {};
            uint8_t* upload_mapping_ {};
            uint8_t* download_mapping_ {};
            std::unique_ptr<VirtualResource> upload_vres_;
            std::unique_ptr<VirtualResource> download_vres_;
        public:
            using AllocInfo = VirtualRingBufferAllocator::AllocInfo;

            RingBuffer(TopGRAMAllocator& ga, uint64_t upload_capacity, uint64_t download_capacity);
            RingBuffer(const RingBuffer&) = delete;
            RingBuffer(RingBuffer&& other) noexcept;
            NO_COPY_MOVE_ASSIGNOP(RingBuffer);

            std::optional<AllocInfo> TryAssignUpload(uint64_t size);
            std::optional<AllocInfo> TryAssignDownload(uint64_t size);
            void ReleaseUpload(const AllocInfo& ai);
            void ReleaseDownload(const AllocInfo& ai);
            uint64_t UploadCapacity() const;
            uint64_t UploadAvailable() const;
            uint8_t* GetUploadMapped() const;
            uint8_t* GetDownloadMapped() const;
            VirtualResourceHandle GetUploadResource() const;
            VirtualResourceHandle GetDownloadResource() const;
            ~RingBuffer();
        };

        struct InflightUpload {
            RingBuffer::AllocInfo alloc;
            uint64_t fence_value;
        };

        struct InflightDownload {
            RingBuffer::AllocInfo alloc;
            std::promise<FixedByteBuffer> promise;
            uint64_t fence_value { 0 };
            bool is_texture { false };
            uint64_t byte_size { 0 };
            UINT num_rows { 0 };
            UINT64 row_size_bytes { 0 };
            UINT row_pitch { 0 };
        };

        struct CopyWorker {
            DMACopyEngine& self_;
            ComPtr<ID3D12CommandQueue> copy_queue_;
            RingBuffer ring_buffer_;
            InflightListQueue<ID3D12GraphicsCommandList, D3D12_COMMAND_LIST_TYPE_COPY, false> inflight_lists_;

            explicit CopyWorker(DMACopyEngine* self);
            CopyWorker(const CopyWorker&) = delete;
            CopyWorker(CopyWorker&& other) noexcept;
            NO_COPY_MOVE_ASSIGNOP(CopyWorker);

            void ReclaimCompleted();
            void Flush();
            void Dispatch();
        private:
            std::deque<InflightUpload> inflight_uploads_;
            std::deque<InflightDownload> inflight_downloads_;
            std::deque<UploadTask> local_upload_;
            std::deque<CopyTask> local_copy_;
            std::deque<DownloadTask> local_download_;
        };

        WorkerGroup::DispatchableHandle<CopyWorker> worker_handle_;
        Handle AllocTaskHandle();

    public:
        DMACopyEngine(DXDevice& device, TopGRAMAllocator& ga, FenceSet& fences, FrameContext& rctx,
            WorkerGroup& wg, uint64_t tlsf_alloc_size,
            uint64_t initial_list_size, uint64_t max_list_size,
            uint64_t upload_ringbuffer_size, uint64_t download_ringbuffer_size);
        NO_COPY_MOVE(DMACopyEngine);

        BufferAllocator& GetBufferAllocator() noexcept;

        Handle UploadBuffer(FixedByteBuffer&& src, VirtualResourceHandle dst, const CopyBufferRegionInfo& info = CopyBufferRegionInfo::UploadInfo());
        Handle UploadTexture(FixedByteBuffer&& src, VirtualResourceHandle dst, const CopyTextureRegionInfo& info = CopyTextureRegionInfo::UploadInfo());
        Handle CopyBuffer(VirtualResourceHandle src, VirtualResourceHandle dst, const CopyBufferRegionInfo& info = CopyBufferRegionInfo::CopyInfo());
        Handle CopyTexture(VirtualResourceHandle src, VirtualResourceHandle dst, const CopyTextureRegionInfo& info = CopyTextureRegionInfo::CopyInfo());
        std::tuple<Handle, std::future<FixedByteBuffer>> DownloadBuffer(VirtualResourceHandle src, const CopyBufferRegionInfo& info = CopyBufferRegionInfo::DownloadInfo());
        std::tuple<Handle, std::future<FixedByteBuffer>> DownloadTexture(VirtualResourceHandle src, const CopyTextureRegionInfo& info = CopyTextureRegionInfo::DownloadInfo());
        bool IsCompleted(Handle h);
        void Sync(Handle h);
        void Flush();
        uint64_t GetUploadRingBufferCapacity() const noexcept;
        ~DMACopyEngine();
    };
}
