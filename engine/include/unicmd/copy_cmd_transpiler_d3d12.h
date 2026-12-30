#pragma once

#include "copy_cmd_list.h"
#include "unicmd_types_transpiler_d3d12.h"

namespace Prism {
    class UniCopyCommandTranspilerD3D12 : public UniCommandTranspilerD3D12<UniCopyCommandList> {
        void ValidateResource(VirtualResourceHandle handle, const char* cmd_name) const {
            if (handle == nullptr || !handle->Instanced()) {
                UNI_TRANSPILER_THROW("Cannot translate '{}': resource or real handle is nullptr", cmd_name);
            }
        }

    public:
        UniCopyCommandTranspilerD3D12(UniCopyCommandList& cmdlist, RenderContext& ctx)
            : UniCommandTranspilerD3D12(cmdlist, ctx, "UniCopyCommandTranspilerD3D12") {}

        void Translate(ID3D12GraphicsCommandList* list) {
            stream_.ReadPosition() = 0;
            uint16_t prefix;
            while (stream_.TryFetch(prefix)) {
                switch (prefix) {
                    case UniCopyCommandPrefix_CopyBuffer: {
                        const auto cmd = TryFetchCmd<UniCopyCommandCopyBuffer>(prefix);
                        const auto& r = cmd.region;
                        ValidateResource(r.src, "CopyBuffer");
                        ValidateResource(r.dst, "CopyBuffer");
                        TranslateCopyBufferD3D12(list, r, r.src->GetResourcePtr(r.src_layer), r.dst->GetResourcePtr(r.dst_layer));
                        break;
                    }
                    case UniCopyCommandPrefix_CopyTexture: {
                        const auto cmd = TryFetchCmd<UniCopyCommandCopyTexture>(prefix);
                        const auto& r = cmd.region;
                        ValidateResource(r.src, "CopyTexture");
                        ValidateResource(r.dst, "CopyTexture");
                        TranslateCopyTextureD3D12(list, list_.rctx_.GetDevice(), r, r.src->GetResourcePtr(r.src_layer), r.dst->GetResourcePtr(r.dst_layer));
                        break;
                    }
                    default: UNI_TRANSPILER_THROW("Unknown UniCopyCommand prefix '0x{:04X}'", prefix);
                }
            }
            if (!stream_.Eof()) UNI_TRANSPILER_THROW("cannot fetch command prefix: command buffer is illegal(EOF)");
        }
    };
}
