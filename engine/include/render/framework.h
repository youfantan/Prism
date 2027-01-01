#pragma once

#include <algorithm>

#include "../base.h"
#include "../microtrace.h"
#include "../utils.h"

namespace Prism
{
    enum class WindowMode : uint16_t {
        WINDOWED,
        FULL_SCREEN,
        BORDERLESS_FULL_SCREEN,
        HEADLESS,
    };

    struct CoreBootstrapParameters {
        uint32_t buffers { 1 };
        uint32_t parallel_threads_count { 1 };
        uint32_t graphics_queue_lists { 4 };
        uint32_t copy_queue_lists { 4 };
        uint32_t rtv_persist_slots_ { 0 };
        uint32_t rtv_transient_slots_per_frame_ { 0 };
        uint32_t dsv_persist_slots_ { 0 };
        uint32_t dsv_transient_slots_per_frame_ { 0 };
        uint32_t bindless_srv_persist_slots_ { 0 };
        uint32_t bindless_srv_transient_slots_per_frame_ { 0 };
        uint32_t bindless_uav_persist_slots_ { 0 };
        uint32_t bindless_uav_transient_slots_per_frame_ { 0 };
        uint32_t persist_resources_slots_hint { 32 };
        uint32_t transient_resources_slots_hint { 32 };
        uint32_t resident_resources_slots_hint { 0 };
        uint64_t main_tlsf_alloc_size { 64ull * 1024 * 1024 };
        uint64_t dma_tlsf_alloc_size { 64ull * 1024 * 1024 };
        uint64_t dma_upload_ringbuffer_size { 64ull * 1024 * 1024 };
        uint64_t dma_download_ringbuffer_size { 64ull * 1024 * 1024 };
        uint64_t persist_resource_size { 64ull * 1024 * 1024 };
        uint64_t resident_resource_size { 0 };
        uint64_t transient_remote_size_per_frame { 0 };
        uint64_t transient_upload_size_per_frame { 8ull * 1024 * 1024 };
        uint64_t transient_readback_size_per_frame { 0 };
    };

    struct BootstrapParameters {
        uint32_t width;
        uint32_t height;
        uint32_t buffers;
        uint32_t fps_limit;
        uint16_t allow_vsync;
        WindowMode full_screen;
        uint32_t parallel_threads_count;
        uint32_t graphics_queue_lists;
        uint32_t copy_queue_lists;
        uint32_t rtv_persist_slots_;
        uint32_t rtv_transient_slots_per_frame_;
        uint32_t dsv_persist_slots_;
        uint32_t dsv_transient_slots_per_frame_;
        uint32_t bindless_srv_persist_slots_;
        uint32_t bindless_srv_transient_slots_per_frame_;
        uint32_t bindless_uav_persist_slots_;
        uint32_t bindless_uav_transient_slots_per_frame_;
        uint32_t persist_resources_slots_hint;
        uint32_t transient_resources_slots_hint;
        uint32_t resident_resources_slots_hint;
        uint64_t main_tlsf_alloc_size;
        uint64_t dma_tlsf_alloc_size;
        uint64_t dma_upload_ringbuffer_size;
        uint64_t dma_download_ringbuffer_size;
        uint64_t persist_resource_size;
        uint64_t resident_resource_size;
        uint64_t transient_remote_size_per_frame;
        uint64_t transient_upload_size_per_frame;
        uint64_t transient_readback_size_per_frame;

        CoreBootstrapParameters ToCoreParams() const noexcept {
            return CoreBootstrapParameters {
                .buffers = buffers,
                .parallel_threads_count = parallel_threads_count,
                .graphics_queue_lists = graphics_queue_lists,
                .copy_queue_lists = copy_queue_lists,
                .rtv_persist_slots_ = rtv_persist_slots_,
                .rtv_transient_slots_per_frame_ = rtv_transient_slots_per_frame_,
                .dsv_persist_slots_ = dsv_persist_slots_,
                .dsv_transient_slots_per_frame_ = dsv_transient_slots_per_frame_,
                .bindless_srv_persist_slots_ = bindless_srv_persist_slots_,
                .bindless_srv_transient_slots_per_frame_ = bindless_srv_transient_slots_per_frame_,
                .bindless_uav_persist_slots_ = bindless_uav_persist_slots_,
                .bindless_uav_transient_slots_per_frame_ = bindless_uav_transient_slots_per_frame_,
                .persist_resources_slots_hint = persist_resources_slots_hint,
                .transient_resources_slots_hint = transient_resources_slots_hint,
                .resident_resources_slots_hint = resident_resources_slots_hint,
                .main_tlsf_alloc_size = main_tlsf_alloc_size,
                .dma_tlsf_alloc_size = dma_tlsf_alloc_size,
                .dma_upload_ringbuffer_size = dma_upload_ringbuffer_size,
                .dma_download_ringbuffer_size = dma_download_ringbuffer_size,
                .persist_resource_size = persist_resource_size,
                .resident_resource_size = resident_resource_size,
                .transient_remote_size_per_frame = transient_remote_size_per_frame,
                .transient_upload_size_per_frame = transient_upload_size_per_frame,
                .transient_readback_size_per_frame = transient_readback_size_per_frame,
            };
        }
    };

    template<typename Engine>
    class Window {
        HWND hwnd_ {};
        Engine* app_ {};
    public:
        static LRESULT CALLBACK RenderWindowProcess(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
            Engine* app = uMsg != WM_NCCREATE ? reinterpret_cast<Engine*>(GetWindowLongPtr(hwnd, GWLP_USERDATA)) : nullptr;
            switch (uMsg) {
                case WM_DESTROY: {
                    PostQuitMessage(0);
                    if (app != nullptr) {
                        app->OnClose(wParam);
                    }
                    return 0;
                }

                case WM_ACTIVATE: {
                    if (app != nullptr) {
                        app->OnActive(wParam);
                    }
                    break;
                }

                case WM_KEYDOWN: {
                    if (app != nullptr) {
                        app->OnKeyDown(wParam);
                    }
                    break;
                }

                case WM_KEYUP: {
                    if (app != nullptr) {
                        app->OnKeyUp(wParam);
                    }
                    break;
                }

                case WM_LBUTTONDOWN:
                case WM_RBUTTONDOWN: {
                    SetCapture(hwnd);
                    if (app != nullptr) {
                        if constexpr (requires { app->OnMouseButtonDown(0, 0, 0); }) {
                            const int x = static_cast<int16_t>(lParam & 0xFFFF);
                            const int y = static_cast<int16_t>((lParam >> 16) & 0xFFFF);
                            app->OnMouseButtonDown(uMsg == WM_LBUTTONDOWN ? 0 : 1, x, y);
                        }
                    }
                    break;
                }

                case WM_LBUTTONUP:
                case WM_RBUTTONUP: {
                    ReleaseCapture();
                    if (app != nullptr) {
                        if constexpr (requires { app->OnMouseButtonUp(0); }) {
                            app->OnMouseButtonUp(uMsg == WM_LBUTTONUP ? 0 : 1);
                        }
                    }
                    break;
                }

                case WM_MOUSEMOVE: {
                    if (app != nullptr) {
                        if constexpr (requires { app->OnMouseMove(0, 0); }) {
                            const int x = static_cast<int16_t>(lParam & 0xFFFF);
                            const int y = static_cast<int16_t>((lParam >> 16) & 0xFFFF);
                            app->OnMouseMove(x, y);
                        }
                    }
                    break;
                }

                case WM_MOUSEWHEEL: {
                    if (app != nullptr) {
                        if constexpr (requires { app->OnMouseWheel(0); }) {
                            app->OnMouseWheel(static_cast<int16_t>((wParam >> 16) & 0xFFFF));
                        }
                    }
                    break;
                }
            }
            return DefWindowProc(hwnd, uMsg, wParam, lParam);
        }

        Window(HINSTANCE hinstance, uint32_t width, uint32_t height, Engine* app, WindowMode mode = WindowMode::WINDOWED) : app_(app) {
            std::wstring class_name = L"Prism Renderer";
            WNDCLASS wc {};
            wc.lpfnWndProc = RenderWindowProcess;
            wc.hInstance = hinstance;
            wc.lpszClassName = class_name.c_str();
            RegisterClass(&wc);
            SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            if (mode == WindowMode::BORDERLESS_FULL_SCREEN) {
                MONITORINFO mi { .cbSize = sizeof(MONITORINFO) };
                GetMonitorInfoW(MonitorFromPoint(POINT { 0, 0 }, MONITOR_DEFAULTTOPRIMARY), &mi);
                hwnd_ = CreateWindowEx(0, class_name.c_str(), L"Prism Renderer", WS_POPUP,
                    mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                    nullptr, nullptr, hinstance, nullptr);
            } else {
                RECT rect { 0, 0, static_cast<LONG>(width), static_cast<LONG>(height) };
                AdjustWindowRectEx(&rect, WS_OVERLAPPEDWINDOW, FALSE, 0);
                hwnd_ = CreateWindowEx(0, class_name.c_str(), L"Prism Renderer", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                    rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr, hinstance, nullptr);
            }
            if (hwnd_ == nullptr) {
                LFATAL("Cannot create Win32 window");
            }
        }

        void Attach() {
            if (hwnd_ != nullptr && IsWindow(hwnd_)) SetWindowLongPtr(hwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app_));
        }

        void Detach() {
            if (hwnd_ != nullptr && IsWindow(hwnd_)) SetWindowLongPtr(hwnd_, GWLP_USERDATA, 0);
        }

        ~Window() {
            if (hwnd_ != nullptr && IsWindow(hwnd_)) {
                SetWindowLongPtr(hwnd_, GWLP_USERDATA, 0);
                DestroyWindow(hwnd_);
            }
        }

        void Show() {
            ShowWindow(hwnd_, SW_SHOW);
        }

        bool FetchMessage() {
            MSG msg {};
            if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE) != 0) {
                TranslateMessage(&msg);
                DispatchMessage(&msg);
                return true;
            }
            return false;
        }

        void SetTitle(const std::string& title) {
            const auto wtitle = StringToWString(title);
            SetWindowTextW(hwnd_, wtitle.c_str());
        }

        HWND GetHandle() {
            return hwnd_;
        }
    };

    class DXDevice {
        ComPtr<IDXGIFactory7> factory_;
        ComPtr<IDXGIAdapter> adapter_;
        ComPtr<ID3D12Device7> device_;
    public:
        DXDevice() {
            DXASSERT(CreateDXGIFactory1(IID_PPV_ARGS(&factory_)));
            DXASSERT(factory_->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter_)));
            DXGI_ADAPTER_DESC desc;
            DXASSERT(adapter_->GetDesc(&desc));
#ifndef NDEBUG
            ComPtr<ID3D12Debug> debug_controller;
            DXASSERT(D3D12GetDebugInterface(IID_PPV_ARGS(&debug_controller)));
            debug_controller->EnableDebugLayer();
#endif
            DXASSERT(D3D12CreateDevice(adapter_.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_)));
#ifndef NDEBUG
            ComPtr<ID3D12InfoQueue> info_queue;
            DXASSERT(device_->QueryInterface(IID_PPV_ARGS(&info_queue)));
            info_queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, true);
            info_queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, true);
            info_queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_WARNING, true);
#endif
            D3D12_FEATURE_DATA_D3D12_OPTIONS5 opts5;
            DXASSERT(device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &opts5, sizeof(opts5)));
            RUNTIME_ASSERT(opts5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1);
        }
        DXDevice(ComPtr<ID3D12Device7>&& dev) : device_(std::move(dev)) {}
        DXDevice(const DXDevice&) = delete;
        DXDevice(DXDevice&& other) noexcept : device_(std::move(other.device_)) {}
        DXDevice& operator=(const DXDevice&) = delete;
        DXDevice& operator=(DXDevice&&) = delete;

        operator ID3D12Device7*() const {
            return device_.Get();
        }

        ID3D12Device7* operator->() const {
            return device_.Get();
        }

        IDXGIFactory* GetFactory() const {
            return factory_.Get();
        }

        bool IsTearingSupported() const {
            BOOL allow_tearing = FALSE;
            return factory_ && SUCCEEDED(factory_->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow_tearing, sizeof(allow_tearing))) && allow_tearing == TRUE;
        }
    };
}
