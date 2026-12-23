#include "../../include/unicmd/copy_cmd_list.h"

namespace Prism {
    void UniCopyCommandList::CopyBuffer(const UniBufferCopyRegion& region) {
        ApplyCopyMask(region.copy_mask, [&](auto i) {
            if (region.src->GetTrackStates(i) != UniResourceStates::COMMON || region.dst->GetTrackStates(i) != UniResourceStates::COMMON) {
                LFATAL("Cannot Execute UniCopyCommandList::CopyBuffer: src (alias '{}') and dst (alias '{}') must be transitioned to COMMON", region.src->alias, region.dst->alias);
            }
        });
        UniCopyCommandCopyBuffer cmd {
            .region = region
        };
        AppendCommand(cmd);
        const uint64_t tracked_mask = region.copy_mask ? region.copy_mask : COPY_MASK_CURRENT_BIT;
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
        ref_layer_masks_[region.src] |= tracked_mask;
        ref_layer_masks_[region.dst] |= tracked_mask;
        ApplyCopyMask(region.copy_mask, [&](auto i) {
            region.src->GetTrackStates(i) = UniResourceStates::COMMON;
            region.dst->GetTrackStates(i) = UniResourceStates::COMMON;
        });
    }

    void UniCopyCommandList::CopyTexture(const UniTextureCopyRegion& region) {
        ApplyCopyMask(region.copy_mask, [&](auto i) {
            if (region.src->GetTrackStates(i) != UniResourceStates::COMMON || region.dst->GetTrackStates(i) != UniResourceStates::COMMON) {
                LFATAL("Cannot Execute UniCopyCommandList::CopyTexture: src (alias '{}') and dst (alias '{}') must be transitioned to COMMON", region.src->alias, region.dst->alias);
            }
        });
        UniCopyCommandCopyTexture cmd {
            .region = region
        };
        AppendCommand(cmd);
        const uint64_t tracked_mask = region.copy_mask ? region.copy_mask : COPY_MASK_CURRENT_BIT;
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
        ref_layer_masks_[region.src] |= tracked_mask;
        ref_layer_masks_[region.dst] |= tracked_mask;
        ApplyCopyMask(region.copy_mask, [&](auto i) {
            region.src->GetTrackStates(i) = UniResourceStates::COMMON;
            region.dst->GetTrackStates(i) = UniResourceStates::COMMON;
        });
    }

    void UniCopyCommandList::Close() {
        FreezeCommandBuffer();
    }
}
