#pragma once

#include "unicmds.h"

namespace Prism {
    constexpr static DXGI_FORMAT GetUniDataFormatD3D12(UniDataFormat format) {
        switch (format) {
            case UniDataFormat::R16_FLOAT : return DXGI_FORMAT_R16_FLOAT;
            case UniDataFormat::R32_FLOAT : return DXGI_FORMAT_R32_FLOAT;
            case UniDataFormat::D32_FLOAT : return DXGI_FORMAT_D32_FLOAT;
            case UniDataFormat::R8G8B8A8_UINT : return DXGI_FORMAT_R8G8B8A8_UINT;
            case UniDataFormat::R8G8B8A8_UNORM : return DXGI_FORMAT_R8G8B8A8_UNORM;
            case UniDataFormat::R8G8B8A8_UNORM_SRGB : return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            default: {
                LFATAL("Unsupport UniDataFormat {}", static_cast<uint32_t>(format));
            }
        }
        return DXGI_FORMAT_UNKNOWN;
    }

    template<typename UniCommandListType>
    struct UniCommandListTrait {
        static_assert("Illgal UniCommnadListType");
    };
    template<>
    struct UniCommandListTrait<UniGraphicsCommandList> {
        constexpr static D3D12_COMMAND_LIST_TYPE ListType = D3D12_COMMAND_LIST_TYPE_DIRECT;
    };

    template<>
    struct UniCommandListTrait<UniCopyCommandList> {
        constexpr static D3D12_COMMAND_LIST_TYPE ListType = D3D12_COMMAND_LIST_TYPE_COPY;
    };

    template<>
    struct UniCommandListTrait<UniComputeCommandList> {
        constexpr static D3D12_COMMAND_LIST_TYPE ListType = D3D12_COMMAND_LIST_TYPE_COMPUTE;
    };
}