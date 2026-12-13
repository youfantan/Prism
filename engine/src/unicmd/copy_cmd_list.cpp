#include "../../include/unicmd/copy_cmd_list.h"

namespace Prism {
    void UniCopyCommandList::CopyBuffer(const UniBufferCopyRegion& region) {
        UniCopyCommandCopyBuffer cmd {
            .region = region
        };
        AppendCommand(cmd);
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
    }

    void UniCopyCommandList::CopyTexture(const UniTextureCopyRegion& region) {
        UniCopyCommandCopyTexture cmd {
            .region = region
        };
        AppendCommand(cmd);
        ref_handles_.insert(region.src);
        ref_handles_.insert(region.dst);
    }

    void UniCopyCommandList::Close() {

    }
}
