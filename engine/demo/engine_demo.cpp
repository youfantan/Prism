#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <vector>

#include "../include/graph/render_graph.h"
#include "../include/render/graphics_pipeline.h"
#include "../include/io/model.h"
#include "../include/render/camera.h"

using namespace Prism;

namespace {
    struct DemoApp {
        bool closed = false;
        FreeCamera* camera { nullptr };
        void OnClose(WPARAM) { closed = true; }
        void OnActive(WPARAM wp) { if (LOWORD(wp) == WA_INACTIVE && camera) camera->ResetInput(); }
        void OnKeyDown(WPARAM key) {
            if (key == VK_ESCAPE) closed = true;
            else if (camera) camera->OnKeyDown(key);
        }
        void OnKeyUp(WPARAM key) { if (camera) camera->OnKeyUp(key); }
        void OnMouseButtonDown(int button, int x, int y) { if (camera) camera->OnMouseButtonDown(button, x, y); }
        void OnMouseButtonUp(int button) { if (camera) camera->OnMouseButtonUp(button); }
        void OnMouseMove(int x, int y) { if (camera) camera->OnMouseMove(x, y); }
        void OnMouseWheel(int delta) { if (camera) camera->OnMouseWheel(delta); }
    };

    struct DrawPushConst {
        XMFLOAT4X4 vp_matrix;
        float camera_pos[4];
        uint32_t primitive_id;
        uint32_t instance_id;
    };

    std::string ResolveFile(std::initializer_list<std::string> candidates) {
        for (const auto& p : candidates) {
            if (std::filesystem::exists(p)) return p;
        }
        LFATAL("Required file not found (first candidate: {})", *candidates.begin());
        return {};
    }

    FixedByteBuffer LoadShaderBlob(BufferAllocator& alloc, const std::string& filename) {
        const auto path = ResolveFile({
            "../shader/engine_demo/" + filename
        });
        auto buf = ReadFileIntoBuffer(alloc, path);
        if (!buf) LFATAL("Failed to read compiled shader '{}'", path);
        return std::move(buf.value());
    }
}

int main() {
    microtrace::common_output_trait_with_console_and_file::configure(-1, _fileno(stdout));
    constexpr uint32_t kWidth = 1920, kHeight = 1080, kBuffers = 2;
    constexpr uint64_t kMaxTextures = 64;
    DemoApp app;
    Window<DemoApp> window(GetModuleHandle(nullptr), kWidth, kHeight, &app);
    DXDevice device;
    TLSFAllocator<HeapAllocator> cpu_alloc(TLSFAllocatorProfile{ .Total = 256 * 1024 * 1024 });
    BufferAllocatorAdapter buffer_alloc(cpu_alloc);
    PrismModelLoader pmloader(buffer_alloc);
    PrismModelLoader::Model model = pmloader.LoadModel("showcase.pm");
}
