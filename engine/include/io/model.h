#pragma once

#include "buffer.h"
#include "../base.h"
#include "../types.h"
#include "../render/descriptor.h"
#include "../render/graphics_pipeline.h"
#include "../render/render_graph.h"
#include "../render/resident.h"

namespace Prism {
    enum class AlphaMode : uint16_t {
        A_OPAQUE = 0, // Fuck microsoft
        A_MASK = 1,
        A_BLEND = 2,
    };

    /* GPU side SSBO bindings */

    struct PrimitiveDesc {
        /* Basic Attributes */
        uint32_t pos_offset { kInvalidU32 };
        uint32_t normal_offset { kInvalidU32 };
        uint32_t tangent_offset { kInvalidU32 };
        uint32_t uv0_offset { kInvalidU32 };
        uint32_t uv1_offset { kInvalidU32 };
        uint32_t color0_offset { kInvalidU32 };
        uint32_t material_index { kInvalidU32 };
        /* Optional Attributes */
        uint32_t color1_offset { kInvalidU32 };
        uint32_t uv2_offset { kInvalidU32 };
        uint32_t uv3_offset { kInvalidU32 };
        uint32_t vertices_count { 0 };
        uint32_t indices_count { 0 };
    };

    struct MaterialDesc {
        uint32_t base_color_image_index { kInvalidU32 };
        uint32_t base_color_image_sampler_index { 0 };
        uint32_t base_color_texcoord_index { 0 };
        uint32_t metallic_roughness_image_index { kInvalidU32 };
        uint32_t metallic_roughness_image_sampler_index { 0 };
        uint32_t metallic_roughness_texcoord_index { 0 };
        uint32_t normal_image_index { kInvalidU32 };
        uint32_t normal_image_sampler_index { 0 };
        uint32_t normal_texcoord_index { 0 };
        uint32_t occlusion_image_index { kInvalidU32 };
        uint32_t occlusion_image_sampler_index { 0 };
        uint32_t occlusion_texcoord_index { 0 };
        uint32_t emissive_image_index { kInvalidU32 };
        uint32_t emissive_image_sampler_index { 0 };
        uint32_t emissive_texcoord_index { 0 };
        uint32_t alpha_mode { static_cast<uint32_t>(AlphaMode::A_OPAQUE) };
        uint32_t double_sided { 0 };
        Vec4DFP32 base_color_factor { 1.0f, 1.0f, 1.0f, 1.0f };
        Vec3DFP32 emissive_factor { 0.0f, 0.0f, 0.0f };
        float emissive_strength { 1.0f };
        float metallic_factor { 1.0f };
        float roughness_factor { 1.0f };
        float normal_scale { 1.0f };
        float occlusion_strength { 1.0f };
        float alpha_cutoff { 0.5f };
        float _padding[2] {};
    };

    struct LightDesc {
        Vec3DFP32 color { 1.0f, 1.0f, 1.0f };
        float intensity { 1.0f };
        Vec3DFP32 direction { 0.0f, 0.0f, -1.0f };
        uint32_t bindless_shadow_map_index { kInvalidU32 };
        Vec3DFP32 position { 0.0f, 0.0f, 0.0f };
        float range { 0.0f };
        Mat4DFP32 shadow_vp {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
        float shadow_bias { 0.0005f };
        float shadow_normal_bias { 0.04f };
        float shadow_texel_size { 0.0f };
        float inner_cone_angle { 0.0f };
        float outer_cone_angle { XM_PIDIV4 };
        uint32_t type { 0 };
        float _padding[2] {};
    };

    struct MotionDesc {
        Mat4DFP32 base_transform;
    };

    static_assert(sizeof(PrimitiveDesc) == 48 && sizeof(MaterialDesc) == 128 && sizeof(MotionDesc) == 64 && sizeof(LightDesc) == 144);

    /* CPU side constant bindings */

    struct DrawConsts {
        uint32_t primitive_id;
        uint32_t bindless_slot_start;
        uint32_t light_count;
        uint32_t _padding[1] {};
        Mat4DFP32 world_transform {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
    };

    static_assert(sizeof(DrawConsts) == 80);

    /* Model Serialization Structure */
    struct PrismModelSerialize {
        using PrismModelDesc = struct PrismModelDesc {
            char magic[6] { 'P', 'R', 'I', 'S', 'M', 0x00 };
            char name[32];
            uint16_t version;
            uint32_t image_desc_count;
            uint32_t sampler_desc_count;
            uint32_t material_desc_count;
            uint32_t light_desc_count;
            uint32_t drawable_primitive_count;
            uint32_t drawable_instance_count;
            uint32_t image_buffer_offset;
            uint32_t image_buffer_length;
            uint32_t vertex_buffer_offset;
            uint32_t vertex_buffer_length;
            uint32_t index_buffer_offset;
            uint32_t index_buffer_length;
        };

        using PrismModelImageDesc = struct PrismModelImageDesc {
            UniDataFormat format;
            uint16_t mip_count;
            uint32_t width;
            uint32_t height;
            uint32_t length;
            uint32_t offset;
        };

        using PrismModelSamplerDesc = struct {
            enum class Filter : uint32_t {
                NEAREST,
                LINEAR,
                NEAREST_MIPMAP_NEAREST,
                LINEAR_MIPMAP_NEAREST,
                NEAREST_MIPMAP_LINEAR,
                LINEAR_MIPMAP_LINEAR,
                FILTER_SIZE,
            };

            enum class Wrap : uint32_t {
                REPEAT,
                CLAMP_TO_EDGE,
                MIRRORED_REPEAT,
                WRAP_SIZE
            };

            Filter mag;
            Filter min;
            Wrap wrap_s;
            Wrap wrap_t;
        };

        using PrismModelMaterialDesc = MaterialDesc;

        using PrismModelPrimitiveDesc = struct PrismModelPrimitive {
            PrimitiveDesc primitive_desc;
            uint32_t indices_offset;
            uint32_t indices_count;
            Mat4DFP32 transform;
            Vec3DFP32 aabb_center;
            Vec3DFP32 aabb_extents;
        };

        using PrismModelInstanceDesc = struct {
            uint64_t instance_id;
            uint32_t primitives_count;
        };

        using PrismModelLightDesc = struct {
            uint64_t uid;
            float color[3];
            float intensity;
            float direction[3]; // Directional & Spot
            float range;
            float position[3]; // Point & Spot
            enum class Type : uint32_t {
                DIRECTIONAL_CAST,
                POINT_CAST,
                SPOT_CAST,
            } type;
            float inner_cone_angle; // Spot only
            float outer_cone_angle; // Spot only
            uint32_t cast_shadow;
        };
    };

    struct PrismModel {
        static constexpr D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS kBLASBuildFlags =
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;

        struct DrawablePrimitive {
            PrimitiveDesc primitive_desc {};
            uint32_t indices_offset {};
            uint32_t indices_count {};
            Mat4DFP32 transform {};
            uint32_t primitive_id {};
            Vec3DFP32 aabb_center {};
            Vec3DFP32 aabb_extents {};
        };

        struct DrawableInstance {
            uint64_t id {};
            std::vector<DrawablePrimitive> primitives;
            std::vector<uint32_t> cached_sort;
            std::vector<std::pair<uint32_t, float>> sort_scratch;
            PersistResourceHandle blas_buffer {};
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO blas_prebuild {};
            std::vector<uint32_t> blas_primitive_indices;
            bool blas_built { false };
        };

        struct StreamedBuffer {
            ResidentResourceHandle resource {};
            StreamingChunkHandle stream_handle { kInvalidStreamingChunk };
        };

        struct StreamedTexture {
            ResidentResourceHandle resource {};
            BindlessHeap::Handle bindless_slot {};
            StreamingChunkHandle stream_handle { kInvalidStreamingChunk };
            PrismModelSerialize::PrismModelImageDesc desc {};
        };

        std::string name;
        std::shared_ptr<FileSource> file_source;
        std::vector<DrawableInstance> instances;
        std::vector<PrismModelSerialize::PrismModelMaterialDesc> materials;
        std::vector<PrismModelSerialize::PrismModelLightDesc> lights;
        std::vector<PrismModelSerialize::PrismModelSamplerDesc> samplers;

        StreamedBuffer material_buffer;
        StreamedBuffer primitive_buffer;
        StreamedBuffer motion_buffer;
        StreamedBuffer vertex_buffer;
        StreamedBuffer index_buffer;

        uint32_t bindless_slot_start { kInvalidU32 };
        std::vector<StreamedTexture> textures;

        PrismModel() = default;
        PrismModel(PrismModel&&) noexcept = default;
        PrismModel& operator=(PrismModel&&) noexcept = default;
        PrismModel(const PrismModel&) = delete;
        PrismModel& operator=(const PrismModel&) = delete;

        bool IsMetadataReady(const StreamingAssetsManager& mgr) const {
            auto ready = [&](const StreamedBuffer& b) {
                return b.stream_handle == kInvalidStreamingChunk || mgr.IsResident(b.stream_handle);
            };
            return ready(material_buffer) && ready(primitive_buffer) && ready(motion_buffer);
        }

        bool IsGeometryReady(const StreamingAssetsManager& mgr) const {
            auto ready = [&](const StreamedBuffer& b) {
                return b.stream_handle == kInvalidStreamingChunk || mgr.IsResident(b.stream_handle);
            };
            return IsMetadataReady(mgr) && ready(vertex_buffer) && ready(index_buffer);
        }

        void AcquireGeometry(StreamingAssetsManager& mgr) const {
            if (vertex_buffer.stream_handle != kInvalidStreamingChunk) mgr.Acquire(vertex_buffer.stream_handle);
            if (index_buffer.stream_handle != kInvalidStreamingChunk) mgr.Acquire(index_buffer.stream_handle);
        }

        void PinGeometry(StreamingAssetsManager& mgr) const {
            if (vertex_buffer.stream_handle != kInvalidStreamingChunk) mgr.Pin(vertex_buffer.stream_handle);
            if (index_buffer.stream_handle != kInvalidStreamingChunk) mgr.Pin(index_buffer.stream_handle);
        }

        bool IsBLASBuilt() const noexcept {
            return std::ranges::all_of(instances, [](const DrawableInstance& inst) {
                return inst.blas_buffer == nullptr || inst.blas_built;
            });
        }

        static XMFLOAT3X4 ToRTTransform3x4(const Mat4DFP32& mat) noexcept {
            return {
                mat.x0, mat.y0, mat.z0, mat.w0,
                mat.x1, mat.y1, mat.z1, mat.w1,
                mat.x2, mat.y2, mat.z2, mat.w2
            };
        }

        std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> BuildInstanceBLASGeometryDescs(
            const DrawableInstance& inst, StructuredUploadArrayView<XMFLOAT3X4>& transforms_upload) const {
            RUNTIME_ASSERT(vertex_buffer.resource != nullptr && vertex_buffer.resource->Instanced());
            RUNTIME_ASSERT(index_buffer.resource != nullptr && index_buffer.resource->Instanced());
            RUNTIME_ASSERT(transforms_upload.Count() >= inst.blas_primitive_indices.size());
            const auto vb_base = vertex_buffer.resource->GetResourcePtr(0)->GetGPUVirtualAddress();
            const auto ib_base = index_buffer.resource->GetResourcePtr(0)->GetGPUVirtualAddress();
            const auto tf_base = transforms_upload.GetResource()->GetResourcePtr(0)->GetGPUVirtualAddress() + transforms_upload.GetOffset();
            std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> descs;
            descs.reserve(inst.blas_primitive_indices.size());
            for (uint32_t i = 0; i < static_cast<uint32_t>(inst.blas_primitive_indices.size()); ++i) {
                const auto& p = inst.primitives[inst.blas_primitive_indices[i]];
                transforms_upload[i] = ToRTTransform3x4(p.transform);
                descs.push_back(D3D12_RAYTRACING_GEOMETRY_DESC {
                    .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                    .Flags = GetAlphaMode(p) == AlphaMode::A_OPAQUE ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE,
                    .Triangles = {
                        .Transform3x4 = tf_base + sizeof(XMFLOAT3X4) * i,
                        .IndexFormat = DXGI_FORMAT_R32_UINT,
                        .VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                        .IndexCount = p.indices_count,
                        .VertexCount = p.primitive_desc.vertices_count,
                        .IndexBuffer = ib_base + static_cast<uint64_t>(p.indices_offset) * sizeof(uint32_t),
                        .VertexBuffer = {
                            .StartAddress = vb_base + p.primitive_desc.pos_offset,
                            .StrideInBytes = sizeof(Vec3DFP32)
                        }
                    }
                });
            }
            return descs;
        }

        void AcquireTexture(StreamingAssetsManager& mgr, size_t idx) const {
            RUNTIME_ASSERT(idx < textures.size());
            if (textures[idx].stream_handle != kInvalidStreamingChunk) mgr.Acquire(textures[idx].stream_handle);
        }

        void AcquireAllTextures(StreamingAssetsManager& mgr) const {
            for (const auto& tex : textures) {
                if (tex.stream_handle != kInvalidStreamingChunk) mgr.Acquire(tex.stream_handle);
            }
        }

        AlphaMode GetAlphaMode(const DrawablePrimitive& prim) const noexcept {
            const uint32_t mat_idx = prim.primitive_desc.material_index;
            if (mat_idx == kInvalidU32 || mat_idx >= materials.size()) return AlphaMode::A_OPAQUE;
            return static_cast<AlphaMode>(materials[mat_idx].alpha_mode);
        }

        bool IsTransparent(const DrawablePrimitive& prim) const noexcept { return GetAlphaMode(prim) == AlphaMode::A_BLEND; }

        bool IsDoubleSided(const DrawablePrimitive& prim) const noexcept {
            const uint32_t mat_idx = prim.primitive_desc.material_index;
            return mat_idx != kInvalidU32 && mat_idx < materials.size() && materials[mat_idx].double_sided != 0;
        }

        struct AlwaysTruePred { bool operator()(const DrawablePrimitive&) const noexcept { return true; } };

        template<bool AscendingOrder, typename Pred = AlwaysTruePred>
        requires std::predicate<Pred, const DrawablePrimitive&>
        const std::vector<uint32_t>& SortInstancePrimitivesByDistance(uint64_t instance_id, const Vec3DFP32& base, Pred&& pred = {}, const Mat4DFP32* world_transform = nullptr) {
            const XMVECTOR base_v = XMVectorSet(base.x, base.y, base.z, 0.0f);
            const XMMATRIX world_m = world_transform ? XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(world_transform)) : XMMatrixIdentity();
            for (auto& inst : instances) {
                if (inst.id != instance_id) continue;
                inst.sort_scratch.clear();
                for (uint32_t i = 0; i < static_cast<uint32_t>(inst.primitives.size()); ++i) {
                    const auto& prim = inst.primitives[i];
                    if (!pred(prim)) continue;
                    const XMMATRIX base_m = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&prim.transform));
                    const XMVECTOR local_c = XMVectorSet(prim.aabb_center.x, prim.aabb_center.y, prim.aabb_center.z, 1.0f);
                    const XMVECTOR world_c = XMVector3TransformCoord(local_c, world_transform ? (base_m * world_m) : base_m);
                    const float dist_sq = XMVectorGetX(XMVector3LengthSq(XMVectorSubtract(world_c, base_v)));
                    inst.sort_scratch.emplace_back(i, dist_sq);
                }
                std::ranges::sort(inst.sort_scratch, [](const auto& a, const auto& b) {
                    return AscendingOrder ? a.second < b.second : a.second > b.second;
                });
                inst.cached_sort.clear();
                inst.cached_sort.reserve(inst.sort_scratch.size());
                for (const auto& [idx, _] : inst.sort_scratch) inst.cached_sort.push_back(idx);
                return inst.cached_sort;
            }
            LFATAL("Cannot execute SortInstancePrimitivesByDistance: instance (uid '{}') not exists", instance_id);
            return instances[0].cached_sort;
        }
    };

    class PrismModelLoader {
        BufferAllocator& allocator_;
        RenderGraph& graph_;
        StreamingAssetsManager& streaming_mgr_;

    public:
        PrismModelLoader(BufferAllocator& allocator, RenderGraph& graph, StreamingAssetsManager& streaming_mgr)
            : allocator_(allocator), graph_(graph), streaming_mgr_(streaming_mgr) {}

        PrismModel LoadModel(const std::string& path) {
            PrismModel model;
            std::ifstream in(path, std::ios::in | std::ios::binary);
            if (!in) LFATAL("Failed while loading model {}: file not exists", path);
            in.seekg(0, std::ios::end);
            const auto full_len = static_cast<uint64_t>(in.tellg());
            in.seekg(0, std::ios::beg);
            if (full_len >= std::numeric_limits<uint32_t>::max()) {
                LFATAL("Failed to parse model {}: model size should less than 4GB", path);
            }

            auto streaming_read = [&]<typename T>(T& dst) {
                in.read(reinterpret_cast<char*>(&dst), sizeof(T));
                if (!in) LFATAL("Failed to parse model {}: model header is illegal", path);
            };

            auto streaming_fetch_vector = [&]<typename T>(std::vector<T>& dst) {
                if (!dst.empty()) {
                    in.read(reinterpret_cast<char*>(dst.data()), static_cast<std::streamsize>(dst.size() * sizeof(T)));
                    if (!in) LFATAL("Failed to parse model {}: model header is illegal", path);
                }
            };

            PrismModelSerialize::PrismModelDesc model_desc {};
            streaming_read(model_desc);
            if (std::memcmp(model_desc.magic, "PRISM", 6) != 0) {
                LFATAL("Failed to parse model {}: invalid PRISM magic header", path);
            }
            model.name.assign(model_desc.name, strnlen(model_desc.name, sizeof(model_desc.name)));

            std::vector<PrismModelSerialize::PrismModelImageDesc> image_descs(model_desc.image_desc_count);
            model.samplers.resize(model_desc.sampler_desc_count);
            streaming_fetch_vector(image_descs);
            streaming_fetch_vector(model.samplers);
            model.materials.resize(model_desc.material_desc_count);
            streaming_fetch_vector(model.materials);
            const uint64_t material_bytes = sizeof(MaterialDesc) * model_desc.material_desc_count;
            FixedByteBuffer material_buf(allocator_, material_bytes);
            if (material_bytes > 0) std::memcpy(material_buf.Data(), model.materials.data(), material_bytes);

            model.lights.resize(model_desc.light_desc_count);
            std::vector<PrismModelSerialize::PrismModelPrimitiveDesc> primitive_descs(model_desc.drawable_primitive_count);
            std::vector<PrismModelSerialize::PrismModelInstanceDesc> instance_descs(model_desc.drawable_instance_count);
            streaming_fetch_vector(model.lights);
            streaming_fetch_vector(primitive_descs);
            streaming_fetch_vector(instance_descs);

            const auto data_offset = static_cast<uint64_t>(in.tellg());
            const uint64_t data_len = full_len - data_offset;
            const uint64_t calc_len = static_cast<uint64_t>(model_desc.image_buffer_length) +
                model_desc.vertex_buffer_length + model_desc.index_buffer_length;
            if (data_len != calc_len) {
                LFATAL("Failed to parse model {}: model data length is illegal. Calculated {} / Real {}", path, calc_len, data_len);
            }
            in.close();

            const uint64_t primitive_bytes = sizeof(PrimitiveDesc) * model_desc.drawable_primitive_count;
            const uint64_t motion_bytes = sizeof(MotionDesc) * model_desc.drawable_primitive_count;
            FixedByteBuffer primitive_buf(allocator_, primitive_bytes);
            FixedByteBuffer motion_buf(allocator_, motion_bytes);
            auto* dst_prims = reinterpret_cast<PrimitiveDesc*>(primitive_buf.Data());
            auto* dst_motions = reinterpret_cast<MotionDesc*>(motion_buf.Data());
            for (uint32_t i = 0; i < model_desc.drawable_primitive_count; ++i) {
                dst_prims[i] = primitive_descs[i].primitive_desc;
                dst_motions[i] = MotionDesc { .base_transform = primitive_descs[i].transform };
            }

            model.instances.resize(model_desc.drawable_instance_count);
            for (uint32_t current_prim_idx = 0, i = 0; i < model_desc.drawable_instance_count; ++i) {
                model.instances[i].id = instance_descs[i].instance_id;
                const uint32_t count = instance_descs[i].primitives_count;
                model.instances[i].primitives.resize(count);
                for (uint32_t j = 0; j < count; ++j) {
                    const uint32_t pid = current_prim_idx + j;
                    const auto& src = primitive_descs[pid];
                    model.instances[i].primitives[j] = {
                        .primitive_desc = src.primitive_desc,
                        .indices_offset = src.indices_offset / static_cast<uint32_t>(sizeof(uint32_t)),
                        .indices_count = src.indices_count,
                        .transform = src.transform,
                        .primitive_id = pid,
                        .aabb_center = src.aabb_center,
                        .aabb_extents = src.aabb_extents
                    };
                }
                current_prim_idx += count;
            }

            model.file_source = std::make_shared<FileSource>(path);

            auto register_mem_buffer = [&](const std::string& suffix, FixedByteBuffer&& buf) -> PrismModel::StreamedBuffer {
                if (buf.GetReadLimit() == 0) return {};
                auto res = graph_.DeclareResidentResource(std::format("{}/{}", model.name, suffix),
                    ResourceDescHelper::Buffer(buf.GetReadLimit()), 1, UniResourceStates::COMMON);
                auto sh = streaming_mgr_.RegisterMemoryChunk(res, std::nullopt, StreamingResourceKind::Buffer, std::move(buf), true);
                return { .resource = res, .stream_handle = sh };
            };

            model.material_buffer = register_mem_buffer("MaterialDesc", std::move(material_buf));
            model.primitive_buffer = register_mem_buffer("PrimitiveDesc", std::move(primitive_buf));
            model.motion_buffer = register_mem_buffer("MotionDesc", std::move(motion_buf));

            auto register_file_buffer = [&](const std::string& suffix, uint64_t file_offset, uint64_t len) -> PrismModel::StreamedBuffer {
                if (len == 0) return {};
                auto res = graph_.DeclareResidentResource(std::format("{}/{}", model.name, suffix),
                    ResourceDescHelper::Buffer(len), 1, UniResourceStates::COMMON);
                auto sh = streaming_mgr_.RegisterChunk(StreamingChunkDesc {
                    .resource = res,
                    .bindless_slot = std::nullopt,
                    .kind = StreamingResourceKind::Buffer,
                    .file_source = model.file_source,
                    .file_offset = file_offset,
                    .byte_size = len,
                    .pinned = false
                });
                return { .resource = res, .stream_handle = sh };
            };

            model.vertex_buffer = register_file_buffer("VertexBuffer", model_desc.vertex_buffer_offset, model_desc.vertex_buffer_length);
            model.index_buffer = register_file_buffer("IndexBuffer", model_desc.index_buffer_offset, model_desc.index_buffer_length);

            auto& device = graph_.GetContext().GetDevice();
            for (const auto [inst_idx, inst] : JointForEach(model.instances)) {
                std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geo_descs;
                inst.blas_primitive_indices.reserve(inst.primitives.size());
                geo_descs.reserve(inst.primitives.size());
                for (const auto [i, p] : JointForEach(inst.primitives)) {
                    if (model.IsTransparent(p)) continue;
                    RUNTIME_ASSERT(p.primitive_desc.vertices_count > 0);
                    inst.blas_primitive_indices.push_back(static_cast<uint32_t>(i));
                    geo_descs.push_back(D3D12_RAYTRACING_GEOMETRY_DESC {
                        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                        .Flags = model.GetAlphaMode(p) == AlphaMode::A_OPAQUE ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE,
                        .Triangles = {
                            .Transform3x4 = 0,
                            .IndexFormat = DXGI_FORMAT_R32_UINT,
                            .VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                            .IndexCount = p.indices_count,
                            .VertexCount = p.primitive_desc.vertices_count,
                            .IndexBuffer = 0,
                            .VertexBuffer = {
                                .StartAddress = 0,
                                .StrideInBytes = sizeof(Vec3DFP32)
                            }
                        }
                    });
                }
                if (geo_descs.empty()) {
                    inst.blas_built = true;
                    continue;
                }
                const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs {
                    .Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
                    .Flags = PrismModel::kBLASBuildFlags,
                    .NumDescs = static_cast<uint32_t>(geo_descs.size()),
                    .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                    .pGeometryDescs = geo_descs.data()
                };
                device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &inst.blas_prebuild);
                if (inst.blas_prebuild.ResultDataMaxSizeInBytes > 0) {
                    inst.blas_buffer = graph_.CreatePersistResource(
                        std::format("{}/BLAS#{}", model.name, inst_idx),
                        ResourceDescHelper::Buffer(inst.blas_prebuild.ResultDataMaxSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS),
                        1, UniResourceStates::ACCELERATION_STRUCTURE_READ
                    );
                }
            }
            model.textures.reserve(image_descs.size());
            auto fallback = streaming_mgr_.GetFallbackTexture();
            for (size_t i = 0; i < image_descs.size(); ++i) {
                const auto& img = image_descs[i];
                auto desc = ResourceDescHelper::Texture2D(img.width, img.height, TranslateDataFormatD3D12(img.format), img.mip_count);
                auto res = graph_.DeclareResidentResource(std::format("{}/Image#{}", model.name, i), desc, 1, UniResourceStates::COMMON);
                auto slot = graph_.ReserveResidentSRV(res, nullptr, fallback);
                if (i == 0) model.bindless_slot_start = static_cast<uint32_t>(slot);
                auto sh = streaming_mgr_.RegisterChunk(StreamingChunkDesc {
                    .resource = res,
                    .bindless_slot = slot,
                    .kind = StreamingResourceKind::Texture2D,
                    .file_source = model.file_source,
                    .file_offset = static_cast<uint64_t>(model_desc.image_buffer_offset) + img.offset,
                    .byte_size = img.length,
                    .pinned = false
                });
                model.textures.push_back(PrismModel::StreamedTexture {
                    .resource = res,
                    .bindless_slot = slot,
                    .stream_handle = sh,
                    .desc = img
                });
            }

            return model;
        }
    };


}
