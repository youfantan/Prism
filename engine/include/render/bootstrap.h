#pragma once
#include <chrono>
#include <functional>
#include <thread>
#include "framework.h"
#include "context.h"
#include "queue.h"
#include "resource.h"
#include "resident.h"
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
        TLSFRAMAllocator<HeapAllocator> ram_alloc_;
        WorkerGroup worker_group_;
        BufferAllocatorAdapter<TLSFRAMAllocator<HeapAllocator>> buf_alloc_;
        FenceSet fences_;
        GraphicsEngine graphics_engine_;
        RenderContext render_ctx_;
        TopGRAMAllocator gram_alloc_;
        DMACopyEngine dma_engine_;
        PersistResourceManager persist_mgr_;
        ResidentResourceManager resident_mgr_;
        BindlessHeap bindless_heap_;
        RTVHeap rtv_heap_;
        DSVHeap dsv_heap_;
        StreamingAssetsManager streaming_mgr_;
        RenderGraph graph_;
        GraphicsPipelineManager gp_mgr_;
        ComputePipelineManager cp_mgr_;
        PrismModelLoader pm_loader_;

    public:
        PrismEngine(const BootstrapParameters& boot_params, HINSTANCE hinst = nullptr)
            : parameters_(boot_params),
              ticker_(parameters_.fps_limit == 0 ? 0.0f : 1.0f / static_cast<float>(parameters_.fps_limit)),
              window_(hinst, boot_params.width, boot_params.height, this, boot_params.full_screen),
              ram_alloc_(TLSFAllocatorProfile { .Total = parameters_.main_tlsf_alloc_size }),
              worker_group_(ram_alloc_, parameters_.parallel_threads_count),
              buf_alloc_(ram_alloc_),
              fences_(device_),
              graphics_engine_(device_, fences_, parameters_.buffers, parameters_.graphics_queue_lists),
              render_ctx_(device_, graphics_engine_, parameters_.allow_vsync != 0, [&](DXGI_SWAP_CHAIN_DESC& desc) {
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
              }),
              gram_alloc_(device_),
              dma_engine_(device_, gram_alloc_, fences_, render_ctx_, worker_group_, parameters_.dma_tlsf_alloc_size,
                  parameters_.buffers, parameters_.copy_queue_lists,
                  parameters_.dma_upload_ringbuffer_size, parameters_.dma_download_ringbuffer_size),
              persist_mgr_(parameters_, gram_alloc_, fences_, worker_group_),
              resident_mgr_(parameters_, gram_alloc_, fences_, worker_group_),
              bindless_heap_(parameters_, render_ctx_, device_),
              rtv_heap_(parameters_, render_ctx_, device_),
              dsv_heap_(parameters_, render_ctx_, device_),
              streaming_mgr_(device_, persist_mgr_, resident_mgr_, bindless_heap_, dma_engine_, worker_group_),
              graph_(parameters_, ram_alloc_, render_ctx_, gram_alloc_, persist_mgr_, resident_mgr_, graphics_engine_, rtv_heap_, dsv_heap_, bindless_heap_),
              gp_mgr_(device_),
              cp_mgr_(device_),
              pm_loader_(dma_engine_.GetBufferAllocator(), graph_, bindless_heap_, streaming_mgr_) {}

        void Start() {
            stop_flag_ = false;
            window_.Attach();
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
                streaming_mgr_.Update(render_ctx_.GetTotalFrames());
                LoopRender();
                worker_group_.Clean();
            });
            ticker_.Start();
            window_.Detach();
            graphics_engine_.Flush();
            dma_engine_.Flush();
        }

        void Stop() {
            stop_flag_ = true;
            ticker_.Stop();
        }

        float GetDeltaTime() const noexcept { return ticker_.GetDeltaTime(); }
        Ticker& GetTicker() { return ticker_; }
        const BootstrapParameters& GetBootParams() const { return parameters_; }
        Window<PrismEngine>& GetWindow() { return window_; }
        DXDevice& GetDevice() { return device_; }
        TLSFRAMAllocator<HeapAllocator>& GetRAMAllocator() { return ram_alloc_; }
        WorkerGroup& GetWorkerGroup() { return worker_group_; }
        BufferAllocatorAdapter<TLSFRAMAllocator<HeapAllocator>>& GetBufferAllocator() { return buf_alloc_; }
        FenceSet& GetFences() { return fences_; }
        GraphicsEngine& GetGraphicsEngine() { return graphics_engine_; }
        DMACopyEngine& GetDMACopyEngine() { return dma_engine_; }
        RenderContext& GetRenderContext() { return render_ctx_; }
        TopGRAMAllocator& GetGRAMAllocator() { return gram_alloc_; }
        PersistResourceManager& GetPersistResourceManager() { return persist_mgr_; }
        ResidentResourceManager& GetResidentResourceManager() { return resident_mgr_; }
        BindlessHeap& GetBindlessHeap() { return bindless_heap_; }
        RTVHeap& GetRTVHeap() { return rtv_heap_; }
        DSVHeap& GetDSVHeap() { return dsv_heap_; }
        StreamingAssetsManager& GetStreamingAssetsManager() { return streaming_mgr_; }
        RenderGraph& GetRenderGraph() { return graph_; }
        GraphicsPipelineManager& GetGraphicsPipelineManager() { return gp_mgr_; }
        ComputePipelineManager& GetComputePipelineManager() { return cp_mgr_; }
        PrismModelLoader& GetPrismModelLoader() { return pm_loader_; }

        virtual ~PrismEngine() {
            window_.Detach();
            Stop();
            graphics_engine_.Flush();
            dma_engine_.Flush();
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
