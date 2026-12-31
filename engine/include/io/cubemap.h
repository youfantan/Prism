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
        struct PrismCubeMapDesc {
            UniDataFormat format { UniDataFormat::BC6H_UF16 };
            uint16_t width {};
            uint16_t mip_levels {};
            uint32_t face_offsets[6] {};
            uint32_t face_sizes[6] {};
        };

        using PrismModelEnvSkyBoxDesc = PrismCubeMapDesc;
        using PrismModelIrradianceMapDesc = PrismCubeMapDesc;
        using PrismModelPrefilteredEnvMapDesc = PrismCubeMapDesc;

        struct PrismModelEnvDesc {
            uint8_t magic[8] { 'P', 'R', 'I', 'S', 'M', 'E', 'N', 'V' };
            char name[32] {};
            uint16_t version { 1 };
            uint16_t _padding0 {};
            PrismCubeMapDesc skybox_desc {};
            PrismCubeMapDesc irradiance_map_desc { .format = UniDataFormat::R16G16B16A16_FLOAT };
            PrismCubeMapDesc prefiltered_env_map_desc {};
        };

        static_assert(sizeof(PrismCubeMapDesc) == 56);
        static_assert(sizeof(PrismModelEnvDesc) == 212);
    };

    class CubeMapLoader;

    struct PrismModelCubeMap {
        struct CubeMapSlice {
            PrismModelEnvSerialize::PrismCubeMapDesc desc {};
            StreamingChunkHandle streaming_handle { kInvalidStreamingChunk };
            ResidentResourceHandle res_handle {};
            BindlessHeap::Handle bindless_slot {};

            bool Valid() const noexcept { return streaming_handle != kInvalidStreamingChunk; }
        };

        std::string name;
        std::shared_ptr<FileSource> file_source;
        CubeMapSlice skybox {};
        CubeMapSlice irradiance {};
        CubeMapSlice prefiltered {};

        void Acquire() const {
            if (mgr_ == nullptr) return;
            for (const auto* s : { &skybox, &irradiance, &prefiltered }) {
                if (s->Valid()) mgr_->Acquire(s->streaming_handle);
            }
        }

        void Pin() const {
            if (mgr_ == nullptr) return;
            for (const auto* s : { &skybox, &irradiance, &prefiltered }) {
                if (s->Valid()) mgr_->Pin(s->streaming_handle);
            }
        }

        void Unpin() const {
            if (mgr_ == nullptr) return;
            for (const auto* s : { &skybox, &irradiance, &prefiltered }) {
                if (s->Valid()) mgr_->Unpin(s->streaming_handle);
            }
        }

        bool IsResident() const { return IsSliceResident(skybox); }
        bool IsIrradianceResident() const { return IsSliceResident(irradiance); }
        bool IsPrefilteredResident() const { return IsSliceResident(prefiltered); }

        ResidentResourceHandle GetHandle() const noexcept { return skybox.res_handle; }
        BindlessHeap::Handle GetBindlessSlot() const noexcept { return skybox.bindless_slot; }
        ResidentResourceHandle GetIrradianceHandle() const noexcept { return irradiance.res_handle; }
        BindlessHeap::Handle GetIrradianceBindlessSlot() const noexcept { return irradiance.bindless_slot; }
        ResidentResourceHandle GetPrefilteredHandle() const noexcept { return prefiltered.res_handle; }
        BindlessHeap::Handle GetPrefilteredBindlessSlot() const noexcept { return prefiltered.bindless_slot; }

    private:
        StreamingAssetsManager* mgr_ { nullptr };

        bool IsSliceResident(const CubeMapSlice& s) const {
            return mgr_ != nullptr && s.Valid() && mgr_->IsResident(s.streaming_handle);
        }

        friend class CubeMapLoader;
    };

    class CubeMapLoader {
        RenderGraph& graph_;
        StreamingAssetsManager& streaming_mgr_;

        PrismModelCubeMap::CubeMapSlice RegisterSlice(const std::string& label, const PrismModelEnvSerialize::PrismCubeMapDesc& d,
            const std::shared_ptr<FileSource>& file_source, uint64_t full_len) {
            const DXGI_FORMAT dxgi_fmt = TranslateDataFormatD3D12(d.format);
            RUNTIME_ASSERT(dxgi_fmt != DXGI_FORMAT_UNKNOWN && d.width > 0 && d.mip_levels > 0);
            const uint64_t data_offset = d.face_offsets[0];
            uint64_t total_bytes = 0;
            for (uint32_t face = 0; face < 6; ++face) {
                RUNTIME_ASSERT(d.face_offsets[face] == data_offset + total_bytes);
                total_bytes += d.face_sizes[face];
            }
            RUNTIME_ASSERT(data_offset + total_bytes <= full_len);

            PrismModelCubeMap::CubeMapSlice slice { .desc = d };
            slice.res_handle = graph_.DeclareResidentResource(
                label, ResourceDescHelper::TextureCube(d.width, dxgi_fmt, d.mip_levels), 1, UniResourceStates::COMMON);
            slice.bindless_slot = graph_.ReserveResidentSRV(slice.res_handle, [&](D3D12_SHADER_RESOURCE_VIEW_DESC& srv) {
                srv.Format = dxgi_fmt;
                srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
                srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                srv.TextureCube = {
                    .MostDetailedMip = 0,
                    .MipLevels = d.mip_levels,
                    .ResourceMinLODClamp = 0.0f
                };
            }, nullptr);
            slice.streaming_handle = streaming_mgr_.RegisterChunk(StreamingChunkDesc {
                .resource = slice.res_handle,
                .bindless_slot = slice.bindless_slot,
                .kind = StreamingResourceKind::Texture2D,
                .file_source = file_source,
                .file_offset = data_offset,
                .byte_size = total_bytes,
                .pinned = false
            });
            return slice;
        }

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

            PrismModelCubeMap cubemap;
            cubemap.mgr_ = &streaming_mgr_;
            cubemap.name.assign(desc.name, strnlen(desc.name, sizeof(desc.name)));
            cubemap.file_source = std::make_shared<FileSource>(path);
            cubemap.skybox = RegisterSlice(std::format("{}/SkyBox", cubemap.name), desc.skybox_desc, cubemap.file_source, full_len);
            if (desc.irradiance_map_desc.width > 0 && desc.irradiance_map_desc.mip_levels > 0) {
                cubemap.irradiance = RegisterSlice(std::format("{}/Irradiance", cubemap.name), desc.irradiance_map_desc, cubemap.file_source, full_len);
            }
            if (desc.prefiltered_env_map_desc.width > 0 && desc.prefiltered_env_map_desc.mip_levels > 0) {
                cubemap.prefiltered = RegisterSlice(std::format("{}/Prefiltered", cubemap.name), desc.prefiltered_env_map_desc, cubemap.file_source, full_len);
            }
            return cubemap;
        }
    };
}
