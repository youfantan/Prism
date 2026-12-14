#include "../../include/unicmd/copy_cmd_list.h"

namespace Prism {
    void UniCopyCommandList::CopyBuffer(const UniBufferCopyRegion& region) {
        UniCopyCommandCopyBuffer cmd {
            .region = region
        };
        AppendCommand(cmd);
        const uint64_t tracked_mask = region.copy_mask ? region.copy_mask : COPY_MASK_CURRENT_BIT;
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
        ref_layer_masks_[region.src] |= tracked_mask;
        ref_layer_masks_[region.dst] |= tracked_mask;
    }

    void UniCopyCommandList::CopyTexture(const UniTextureCopyRegion& region) {
        UniCopyCommandCopyTexture cmd {
            .region = region
        };
        AppendCommand(cmd);
        const uint64_t tracked_mask = region.copy_mask ? region.copy_mask : COPY_MASK_CURRENT_BIT;
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
        ref_layer_masks_[region.src] |= tracked_mask;
        ref_layer_masks_[region.dst] |= tracked_mask;
    }

    void UniCopyCommandList::Close() {
        for (auto h : ref_handles_) {
            begin_states_[h] = UniResourceStates::COMMON;
        }
    }
}
