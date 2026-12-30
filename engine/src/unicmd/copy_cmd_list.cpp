#include "../../include/unicmd/copy_cmd_list.h"

namespace Prism {
    void UniCopyCommandList::CopyBuffer(const UniBufferCopyRegion& region) {
        if ((IsRemoteMemory(region.src->mem_type) && region.src->GetTrackStates(region.src_layer) != UniResourceStates::COMMON) ||
            (IsRemoteMemory(region.dst->mem_type) && region.dst->GetTrackStates(region.dst_layer) != UniResourceStates::COMMON)) {
            LFATAL("Cannot Execute UniCopyCommandList::CopyBuffer: remote src (alias '{}') and dst (alias '{}') must be in COMMON state", region.src->alias, region.dst->alias);
        }
        UniCopyCommandCopyBuffer cmd {
            .region = region
        };
        AppendCommand(cmd);
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
        ref_layer_masks_[region.src] |= (1ull << (region.src->layers == 1 ? 0 : region.src_layer));
        ref_layer_masks_[region.dst] |= (1ull << (region.dst->layers == 1 ? 0 : region.dst_layer));
    }

    void UniCopyCommandList::CopyTexture(const UniTextureCopyRegion& region) {
        if ((IsRemoteMemory(region.src->mem_type) && region.src->GetTrackStates(region.src_layer) != UniResourceStates::COMMON) ||
            (IsRemoteMemory(region.dst->mem_type) && region.dst->GetTrackStates(region.dst_layer) != UniResourceStates::COMMON)) {
            LFATAL("Cannot Execute UniCopyCommandList::CopyTexture: remote src (alias '{}') and dst (alias '{}') must be in COMMON state", region.src->alias, region.dst->alias);
        }
        UniCopyCommandCopyTexture cmd {
            .region = region
        };
        AppendCommand(cmd);
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
        ref_layer_masks_[region.src] |= (1ull << (region.src->layers == 1 ? 0 : region.src_layer));
        ref_layer_masks_[region.dst] |= (1ull << (region.dst->layers == 1 ? 0 : region.dst_layer));
    }

    void UniCopyCommandList::Close() {
        FreezeCommandBuffer();
    }
}
