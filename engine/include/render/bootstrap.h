#pragma once
#include <chrono>
#include <functional>
#include <thread>
#include "framework.h"
#include "context.h"
#include "queue.h"
#include "resource.h"
#include "residency.h"
#include "render_graph.h"
#include "../io/model.h"

namespace Prism {
    class Ticker {
        using Clock = std::chrono::steady_clock;

        float dur_ { 0.0f }; // seconds; <= 0 means no wait
        std::function<void(Ticker&)> callback_;
        bool running_ { false };
        float delta_time_ { 0.0f };
    public:
        explicit Ticker(float dur = 0.0f) : dur_(dur > 0.0f ? dur : 0.0f) {}
        NO_COPY_MOVE(Ticker);

        void BindTask(std::function<void(Ticker&)> task) { callback_ = std::move(task); }
        void SetDuration(float dur) { dur_ = dur > 0.0f ? dur : 0.0f; }
        float GetDuration() const noexcept { return dur_; }
        float GetDeltaTime() const noexcept { return delta_time_; }
        bool IsRunning() const noexcept { return running_; }
        void Stop() noexcept { running_ = false; }

        void Start() {
            if (running_ || !callback_) return;
            running_ = true;
            auto last_tick = Clock::now();
            auto next_tick = last_tick;
            while (running_) {
                const auto tick_start = Clock::now();
                delta_time_ = std::chrono::duration<float>(tick_start - last_tick).count();
                last_tick = tick_start;
                callback_(*this);
                if (!running_ || dur_ <= 0.0f) {
                    next_tick = Clock::now();
                    continue;
                }
                const auto interval = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(dur_));
                next_tick += interval;
                const auto now = Clock::now();
                if (next_tick <= now) {
                    next_tick = now;
                } else {
                    std::this_thread::sleep_until(next_tick);
                }
            }
        }
    };

    class PrismEngine {
        BootstrapParameters parameters_;
        bool stop_flag_ {};
        Ticker ticker_;
        Window<PrismEngine> window_;
        DXDevice device_;
        TLSFAllocator<HeapAllocator> ram_alloc_;
        WorkerGroup worker_group_;
        BufferAllocatorAdapter<TLSFAllocator<HeapAllocator>> buf_alloc_;
        FenceSet fences_;
        GraphicsCommandQueue graphics_queue_;
        CopyCommandQueue copy_queue_;
        TopGRAMProfile gram_alloc_prof_;
        RenderContext render_ctx_;
        TopGRAMAllocator gram_alloc_;
        ResourceManager res_mgr_;
        BindlessHeap bindless_heap_;
        RTVHeap rtv_heap_;
        DSVHeap dsv_heap_;
        ResidencyManager rsd_mgr_;
        RenderGraph graph_;
        GraphicsPipelineManager gp_mgr_;
        ComputePipelineManager cp_mgr_;
        PrismModelLoader pm_loader_;

    public:
        PrismEngine(const BootstrapParameters& boot_params, HINSTANCE hinst = nullptr) : parameters_(boot_params),
        ticker_(parameters_.fps_limit == 0 ? 0.0f : 1.0f / static_cast<float>(parameters_.fps_limit)),
        window_(hinst, boot_params.width, boot_params.height, this, boot_params.full_screen),
        ram_alloc_(TLSFAllocatorProfile{ .Total = parameters_.main_tlsf_alloc_size }),
        worker_group_(ram_alloc_, parameters_.parallel_threads_count),
        buf_alloc_(ram_alloc_),
        fences_(device_),
        graphics_queue_(device_, fences_, parameters_.graphics_queue_lists),
        copy_queue_(device_, fences_, parameters_.copy_queue_lists),
        render_ctx_(device_, graphics_queue_, parameters_.allow_vsync != 0, [&](DXGI_SWAP_CHAIN_DESC& desc) {
            desc.BufferCount = parameters_.buffers;
            desc.BufferDesc.Width = parameters_.width;
            desc.BufferDesc.Height = parameters_.height;
            desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.OutputWindow = window_.GetHandle();
            desc.SampleDesc.Count = 1;
            desc.Windowed = TRUE;
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            if (parameters_.full_screen == WindowMode::FULL_SCREEN) {
                desc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
            } else if (!parameters_.allow_vsync && device_.IsTearingSupported()) {
                desc.Flags |= DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
            }
            gram_alloc_prof_ = {
                .persist_buffer_size = parameters_.persist_buffer_size + parameters_.residency_buffer_limit,
                .persist_texture_size = parameters_.persist_texture_size + parameters_.residency_texture_limit,
                .per_frame_transient_size = parameters_.per_frame_transient_size,
                .upload_size = parameters_.upload_ringbuffer_size + parameters_.per_frame_constant_buffer_size * parameters_.buffers,
                .readback_size = parameters_.readback_buffer_size,
                .buffer_count = parameters_.buffers
            };
        }),
        gram_alloc_(device_, gram_alloc_prof_),
        res_mgr_(fences_, render_ctx_, gram_alloc_, worker_group_, parameters_.resources_slots_hint, parameters_.persist_buffer_size, parameters_.persist_texture_size, parameters_.residency_buffer_limit, parameters_.residency_texture_limit),
        bindless_heap_(device_, render_ctx_, parameters_.bindless_persist_srv_slots, parameters_.bindless_persist_uav_slots, parameters_.per_frame_bindless_transient_srv_slots, parameters_.per_frame_bindless_transient_uav_slots),
        rtv_heap_(device_, render_ctx_, parameters_.rtv_heap_slots, parameters_.per_frame_rtv_transient_slots),
        dsv_heap_(device_, render_ctx_, parameters_.dsv_heap_slots, parameters_.per_frame_dsv_transient_slots),
        rsd_mgr_(res_mgr_, bindless_heap_, worker_group_, copy_queue_, parameters_.residency_tlsf_alloc_size, parameters_.upload_ringbuffer_size, parameters_.residency_buffer_limit, parameters_.residency_texture_limit),
        graph_(ram_alloc_, render_ctx_, res_mgr_, graphics_queue_, copy_queue_, rtv_heap_, dsv_heap_, bindless_heap_, parameters_.per_frame_transient_size, parameters_.per_frame_constant_buffer_size),
        gp_mgr_(device_),
        cp_mgr_(device_),
        pm_loader_(buf_alloc_) {

        }

        void Start() {
            stop_flag_ = false;
            window_.Show();
            if (parameters_.full_screen == WindowMode::FULL_SCREEN) {
                render_ctx_.SetFullscreenState(true);
            }
            worker_group_.Start();
            ticker_.BindTask([this](Ticker& ticker) {
                while (window_.FetchMessage()) {}
                if (stop_flag_) {
                    ticker.Stop();
                    return;
                }
                LoopRender();
                worker_group_.Clean();
            });
            ticker_.Start();
            graphics_queue_.Flush();
            copy_queue_.Flush();
            worker_group_.Stop();
        }

        void Stop() {
            stop_flag_ = true;
            ticker_.Stop();
        }

        float GetDeltaTime() const noexcept {
            return ticker_.GetDeltaTime();
        }

        Ticker& GetTicker() {
            return ticker_;
        }

        const BootstrapParameters& GetBootParams() const {
            return parameters_;
        }

        Window<PrismEngine>& GetWindow() {
            return window_;
        }

        DXDevice& GetDevice() {
            return device_;
        }

        TLSFAllocator<HeapAllocator>& GetRAMAllocator() {
            return ram_alloc_;
        }

        WorkerGroup& GetWorkerGroup() {
            return worker_group_;
        }

        BufferAllocatorAdapter<TLSFAllocator<HeapAllocator>>& GetBufferAllocator() {
            return buf_alloc_;
        }

        FenceSet& GetFences() {
            return fences_;
        }

        GraphicsCommandQueue& GetGraphicsCommandQueue() {
            return graphics_queue_;
        }

        CopyCommandQueue& GetCopyCommandQueue() {
            return copy_queue_;
        }

        RenderContext& GetRenderContext() {
            return render_ctx_;
        }

        TopGRAMAllocator& GetGRAMAllocator() {
            return gram_alloc_;
        }

        ResourceManager& GetResourceManager() {
            return res_mgr_;
        }

        BindlessHeap& GetBindlessHeap() {
            return bindless_heap_;
        }

        RTVHeap& GetRTVHeap() {
            return rtv_heap_;
        }

        DSVHeap& GetDSVHeap() {
            return dsv_heap_;
        }

        ResidencyManager& GetResidencyManager() {
            return rsd_mgr_;
        }

        RenderGraph& GetRenderGraph() {
            return graph_;
        }

        GraphicsPipelineManager& GetGraphicsPipelineManager() {
            return gp_mgr_;
        }

        ComputePipelineManager& GetComputePipelineManager() {
            return cp_mgr_;
        }

        PrismModelLoader& GetPrismModelLoader() {
            return pm_loader_;
        }

        virtual ~PrismEngine() {
            window_.Detach();
            Stop();
            graphics_queue_.Flush();
            copy_queue_.Flush();
            worker_group_.Stop();
        }

        virtual void OnClose(WPARAM) = 0;
        virtual void OnActive(WPARAM wp) = 0;
        virtual void OnKeyDown(WPARAM key) = 0;
        virtual void OnKeyUp(WPARAM key) = 0;
        virtual void OnMouseButtonDown(int button, int x, int y) = 0;
        virtual void OnMouseButtonUp(int button) = 0;
        virtual void OnMouseMove(int x, int y) = 0;
        virtual void OnMouseWheel(int delta) = 0;

        virtual void LoopRender() = 0;
    };
}
