#pragma once

#include "../base.h"

namespace Prism {
    struct PrismModelEnvSerialize {
        struct PrismModelEnvSkyBoxDesc {
            uint32_t face0_offset;
            uint32_t face0_size;
            uint32_t face1_offset;
            uint32_t face1_size;
            uint32_t face2_offset;
            uint32_t face2_size;
            uint32_t face3_offset;
            uint32_t face3_size;
            uint32_t face4_offset;
            uint32_t face4_size;
            uint32_t face5_offset;
            uint32_t face5_size;
            uint16_t width;
            uint16_t mip_levels;
        };

        struct PrismModelEnvDesc {
            uint8_t magic[8] = { 'P', 'R', 'I', 'S', 'M', 'E', 'N', 'V' };
            char name[32];
            uint16_t version;
            uint16_t _padding0;
            PrismModelEnvSkyBoxDesc skybox_desc;
        };
    };
}