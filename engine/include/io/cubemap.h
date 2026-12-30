#pragma once

#include <cstring>
#include <format>
#include <fstream>
#include <memory>
#include <string>

#include "../base.h"
#include "../microtrace.h"
#include "../render/render_graph.h"
#include "../render/resident.h"

namespace Prism {
    struct PrismModelEnvSerialize {
        struct PrismModelEnvSkyBoxDesc {
            UniDataFormat format { UniDataFormat::BC6H_UF16 };
            uint16_t width {};
            uint16_t mip_levels {};
            uint32_t face_offsets[6] {};
            uint32_t face_sizes[6] {};
        };

        struct PrismModelEnvDesc {
            uint8_t magic[8] { 'P', 'R', 'I', 'S', 'M', 'E', 'N', 'V' };
            char name[32] {};
            uint16_t version { 1 };
            uint16_t _padding0 {};
            PrismModelEnvSkyBoxDesc skybox_desc {};
        };

        static_assert(sizeof(PrismModelEnvSkyBoxDesc) == 56);
        static_assert(sizeof(PrismModelEnvDesc) == 100);
    };

    class CubeMapLoader;

    struct PrismModelCubeMap {
        std::string name;
        std::shared_ptr<FileSource> file_source;
        PrismModelEnvSerialize::PrismModelEnvSkyBoxDesc desc {};
        StreamingChunkHandle streaming_handle { kInvalidStreamingChunk };
        ResidentResourceHandle res_handle {};
        BindlessHeap::Handle bindless_slot {};

        void Acquire() const {
            if (mgr_ != nullptr && streaming_handle != kInvalidStreamingChunk) mgr_->Acquire(streaming_handle);
        }

        void Pin() const {
            if (mgr_ != nullptr && streaming_handle != kInvalidStreamingChunk) mgr_->Pin(streaming_handle);
        }

        void Unpin() const {
            if (mgr_ != nullptr && streaming_handle != kInvalidStreamingChunk) mgr_->Unpin(streaming_handle);
        }

        bool IsResident() const {
            return mgr_ != nullptr && streaming_handle != kInvalidStreamingChunk && mgr_->IsResident(streaming_handle);
        }

        ResidentResourceHandle GetHandle() const noexcept { return res_handle; }
        BindlessHeap::Handle GetBindlessSlot() const noexcept { return bindless_slot; }

    private:
        StreamingAssetsManager* mgr_ { nullptr };

        friend class CubeMapLoader;
    };

    class CubeMapLoader {
        RenderGraph& graph_;
        StreamingAssetsManager& streaming_mgr_;

    public:
        CubeMapLoader(RenderGraph& graph, StreamingAssetsManager& streaming_mgr)
            : graph_(graph), streaming_mgr_(streaming_mgr) {}

        PrismModelCubeMap LoadCubeMap(const std::string& path) {
            std::ifstream in(path, std::ios::in | std::ios::binary | std::ios::ate);
            if (!in) LFATAL("Cannot load CubeMap '{}': file does not exist", path);
            const auto full_len = static_cast<uint64_t>(in.tellg());
            in.seekg(0, std::ios::beg);

            PrismModelEnvSerialize::PrismModelEnvDesc desc {};
            if (!in.read(reinterpret_cast<char*>(&desc), sizeof(desc))) {
                LFATAL("Cannot load CubeMap '{}': invalid header", path);
            }
            if (std::memcmp(desc.magic, "PRISMENV", 8) != 0) {
                LFATAL("Cannot load CubeMap '{}': invalid PRISMENV magic", path);
            }
            in.close();

            const auto& sb = desc.skybox_desc;
            const DXGI_FORMAT dxgi_fmt = TranslateDataFormatD3D12(sb.format);
            RUNTIME_ASSERT(dxgi_fmt != DXGI_FORMAT_UNKNOWN && sb.width > 0 && sb.mip_levels > 0);

            const uint64_t data_offset = sb.face_offsets[0];
            uint64_t total_bytes = 0;
            for (uint32_t face = 0; face < 6; ++face) {
                RUNTIME_ASSERT(sb.face_offsets[face] == data_offset + total_bytes);
                total_bytes += sb.face_sizes[face];
            }
            RUNTIME_ASSERT(data_offset + total_bytes <= full_len);

            PrismModelCubeMap cubemap;
            cubemap.mgr_ = &streaming_mgr_;
            cubemap.name.assign(desc.name, strnlen(desc.name, sizeof(desc.name)));
            cubemap.desc = sb;
            cubemap.file_source = std::make_shared<FileSource>(path);
            cubemap.res_handle = graph_.DeclareResidentResource(
                std::format("{}/SkyBox", cubemap.name),
                ResourceDescHelper::TextureCube(sb.width, dxgi_fmt, sb.mip_levels),
                1, UniResourceStates::COMMON
            );
            cubemap.bindless_slot = graph_.ReserveResidentSRV(cubemap.res_handle, [&](D3D12_SHADER_RESOURCE_VIEW_DESC& srv) {
                srv.Format = dxgi_fmt;
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
                srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                srv.TextureCube = {
                    .MostDetailedMip = 0,
                    .MipLevels = sb.mip_levels,
                    .ResourceMinLODClamp = 0.0f
                };
            }, nullptr);
            cubemap.streaming_handle = streaming_mgr_.RegisterChunk(StreamingChunkDesc {
                .resource = cubemap.res_handle,
                .bindless_slot = cubemap.bindless_slot,
                .kind = StreamingResourceKind::Texture2D,
                .file_source = cubemap.file_source,
                .file_offset = data_offset,
                .byte_size = total_bytes,
                .pinned = false
            });
            return cubemap;
        }
    };
}
