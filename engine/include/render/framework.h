#pragma once

#include <algorithm>

#include "../base.h"
#include "../microtrace.h"
#include "../utils.h"

namespace Prism
{
    template<typename Context>
    class Engine;

    template<typename Engine>
    class Window {
        HWND hwnd_;
    public:
        static LRESULT CALLBACK RenderWindowProcess(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
            Engine* app = nullptr;
            if (uMsg != WM_NCCREATE) {
                app = reinterpret_cast<Engine*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
            }
            switch (uMsg) {
                case WM_NCCREATE: {
                    auto* cs = reinterpret_cast<CREATESTRUCT*>(lParam);
                    app = static_cast<Engine*>(cs->lpCreateParams);
                    SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(app));
                    break;
                }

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

        Window(HINSTANCE hinstance, uint32_t width, uint32_t height, Engine* app) {
            std::wstring class_name = L"Prism Renderer";
            WNDCLASS wc {};
            wc.lpfnWndProc = RenderWindowProcess;
            wc.hInstance = hinstance;
            wc.lpszClassName = class_name.c_str();
            RegisterClass(&wc);
            hwnd_ = CreateWindowEx(0, class_name.c_str(), L" Prism Renderer", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, width, height, nullptr, nullptr, hinstance, app);
            if (hwnd_ == nullptr) {
                LFATAL("Cannot create Win32 window");
            }
        }

        void Show() {
            ShowWindow(hwnd_, true);
        }

        bool FetchMessage() {
            MSG msg {};
            if (PeekMessage(&msg, hwnd_, 0, 0, PM_REMOVE) != 0) {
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

    struct EngineConfig {
        uint64_t max_command_lists_per_queue;
    };

    class DXDevice {
        ComPtr<IDXGIFactory7> factory_;
        ComPtr<IDXGIAdapter> adapter_;
        ComPtr<ID3D12Device> device_;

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
            D3D12CreateDevice(adapter_.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_));
#ifndef NDEBUG
            ComPtr<ID3D12InfoQueue> info_queue;
            DXASSERT(device_->QueryInterface(IID_PPV_ARGS(&info_queue)));
            info_queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_CORRUPTION, true);
            info_queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_ERROR, true);
            info_queue->SetBreakOnSeverity(D3D12_MESSAGE_SEVERITY_WARNING, true);
#endif
        }
        DXDevice(ComPtr<ID3D12Device>&& dev) : device_(std::move(dev)) {}
        DXDevice(const DXDevice&) = delete;
        DXDevice(DXDevice&& other) noexcept : device_(std::move(other.device_)) {}
        DXDevice& operator=(const DXDevice&) = delete;
        DXDevice& operator=(DXDevice&&) = delete;

        operator ID3D12Device*() const {
            return device_.Get();
        }

        ID3D12Device* operator->() const {
            return device_.Get();
        }

        IDXGIFactory* GetFactory() const {
            return factory_.Get();
        }
    };

    template<typename Context>
    class Engine {
        Context context_;
    public:
        Engine(Context&& ctx) : context_(std::move(ctx)) {

        }

        Context& GetContext() {
            return context_;
        }
    };
}
