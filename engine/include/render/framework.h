#pragma once

#include <algorithm>

#include "../base.h"
#include "../microtrace.h"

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

        HWND GetHandle() {
            return hwnd_;
        }
    };

    struct EngineConfig {
        uint64_t max_command_lists_per_queue;
    };

    class DXDevice {
        ComPtr<ID3D12Device> device_;

    public:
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
    };

    struct EngineContext {
        DXDevice& GetDevice() {
            return device;
        }

        const EngineConfig& GetConfig() const {
            return config;
        }
    private:
        EngineConfig config;
        DXDevice device;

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
