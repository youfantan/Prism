#pragma once

#include "buffer.h"
#include "../base.h"
#include "../types.h"
#include "../render/graphics_pipeline.h"
#include "../render/residency.h"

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
        float _padding[2];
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

    struct PrismModelResidencyAssets {
        std::string name;

        struct Primitive {
            PrimitiveDesc primitive_desc;
            uint32_t indices_offset;
            uint32_t indices_count;
            Mat4DFP32 transform;
            uint32_t primitive_id;
        };

        struct Sampler {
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

        struct Instance {
            std::vector<Primitive> primitives;
            uint64_t id;
        };

        struct Image {
            UniDataFormat format;
            uint16_t mip_count;
            uint32_t width;
            uint32_t height;
            ByteBufferSpanView buffer;
        };

        struct Meta {
            PrismModelSerialize::PrismModelDesc model_desc {};
            std::vector<PrismModelSerialize::PrismModelImageDesc> image_desc;
            std::vector<PrismModelSerialize::PrismModelSamplerDesc> sampler_desc;
            std::vector<PrismModelSerialize::PrismModelLightDesc> light_desc;
            std::vector<PrismModelSerialize::PrismModelPrimitiveDesc> primitive_desc;
            std::vector<PrismModelSerialize::PrismModelInstanceDesc> instance_desc;

            lazy<FixedByteBuffer> material_desc_buffer;
            lazy<FixedByteBuffer> primitive_desc_buffer;
            lazy<FixedByteBuffer> motion_desc_buffer;

            std::vector<Instance> instances;
            uint32_t data_offset {};
            uint32_t data_len {};
            uint32_t full_len {};
            lazy<std::ifstream> fs;

            Meta() = default;
            Meta(const Meta&) = delete;
            Meta(Meta&& other) noexcept
                : model_desc(other.model_desc),
                  image_desc(std::move(other.image_desc)),
                  sampler_desc(std::move(other.sampler_desc)),
                  light_desc(std::move(other.light_desc)),
                  primitive_desc(std::move(other.primitive_desc)),
                  instance_desc(std::move(other.instance_desc)),
                  material_desc_buffer(std::move(other.material_desc_buffer)),
                  primitive_desc_buffer(std::move(other.primitive_desc_buffer)),
                  motion_desc_buffer(std::move(other.motion_desc_buffer)),
                  instances(std::move(other.instances)),
                  data_offset(std::exchange(other.data_offset, 0)),
                  data_len(std::exchange(other.data_len, 0)),
                  full_len(std::exchange(other.full_len, 0)),
                  fs(std::move(other.fs)) {}
            NO_COPY_MOVE_ASSIGNOP(Meta);

            void Init(const PrismModelSerialize::PrismModelDesc& desc) {
                model_desc = desc;
                image_desc.resize(desc.image_desc_count);
                sampler_desc.resize(desc.sampler_desc_count);
                light_desc.resize(desc.light_desc_count);
                primitive_desc.resize(desc.drawable_primitive_count);
                instance_desc.resize(desc.drawable_instance_count);
            }

            uint32_t CalcDataLength() const {
                return model_desc.image_buffer_length + model_desc.vertex_buffer_length + model_desc.index_buffer_length;
            }
        } meta;

        struct LoadedData {
            FixedByteBuffer model_buffer;
            ByteBufferSpanView image_buffer_view;
            ByteBufferSpanView vertex_buffer_view;
            ByteBufferSpanView index_buffer_view;
            ByteBufferSpanView material_desc_buffer_view;
            ByteBufferSpanView primitive_desc_buffer_view;
            ByteBufferSpanView motion_desc_buffer_view;
            std::vector<Image> images;

            LoadedData(Meta& meta, BufferAllocator& alloc)
                : model_buffer(alloc, meta.data_len, meta.data_len, meta.data_len),
                  image_buffer_view(model_buffer, meta.model_desc.image_buffer_offset - meta.data_offset, meta.model_desc.image_buffer_length),
                  vertex_buffer_view(model_buffer, meta.model_desc.vertex_buffer_offset - meta.data_offset, meta.model_desc.vertex_buffer_length),
                  index_buffer_view(model_buffer, meta.model_desc.index_buffer_offset - meta.data_offset, meta.model_desc.index_buffer_length),
                  material_desc_buffer_view(meta.material_desc_buffer.get(), 0, meta.material_desc_buffer.get().GetReadLimit()),
                  primitive_desc_buffer_view(meta.primitive_desc_buffer.get(), 0, meta.primitive_desc_buffer.get().GetReadLimit()),
                  motion_desc_buffer_view(meta.motion_desc_buffer.get(), 0, meta.motion_desc_buffer.get().GetReadLimit()) {
                images.reserve(meta.image_desc.size());
                for (const auto& [format, mip_count, width, height, length, offset] : meta.image_desc) {
                    images.emplace_back(format, mip_count, width, height, image_buffer_view.Subspan(offset, length));
                }
            }

            LoadedData(const LoadedData&) = delete;
            LoadedData(LoadedData&& other) noexcept
                : model_buffer(std::move(other.model_buffer)),
                  image_buffer_view(other.image_buffer_view),
                  vertex_buffer_view(other.vertex_buffer_view),
                  index_buffer_view(other.index_buffer_view),
                  material_desc_buffer_view(other.material_desc_buffer_view),
                  primitive_desc_buffer_view(other.primitive_desc_buffer_view),
                  motion_desc_buffer_view(other.motion_desc_buffer_view),
                  images(std::move(other.images)) {}

            ~LoadedData() = default;
        };
        std::optional<LoadedData> loaded_data_opt;

        using GraphicsPipelineResourceBindings = PipelineResourceDependencies<
            BindlessHeapBinding<D3D12_SHADER_VISIBILITY_ALL>,
            ReadOnlySSBOBinding<0, 0, D3D12_SHADER_VISIBILITY_ALL>, /* VertexBuffer SSBO Binding */
            ReadOnlySSBOBinding<1, 0, D3D12_SHADER_VISIBILITY_ALL>, /* PrimitiveDesc SSBO Binding */
            ReadOnlySSBOBinding<2, 0, D3D12_SHADER_VISIBILITY_ALL>, /* MaterialDesc SSBO Binding */
            ReadOnlySSBOBinding<3, 0, D3D12_SHADER_VISIBILITY_ALL>, /* InstanceInfo SSBO Binding */
            Const32BitsBinding<DrawConsts, 0, 0, D3D12_SHADER_VISIBILITY_ALL> /* Draw Constants */
        >;

        using GraphicsPipelineIABindings = GraphicsPipelineIADependencies<
            IndexBufferBinding<DXGI_FORMAT_R32_UINT> /* IndexBuffer */
        >;

        VirtualResourceHandle vertex_buffer_ssbo {};
        VirtualResourceHandle index_buffer_ssbo {};
        VirtualResourceHandle material_desc_ssbo {};
        VirtualResourceHandle primitive_desc_ssbo {};
        VirtualResourceHandle motion_desc_ssbo {};
        uint64_t bindless_slot_start {};
        std::vector<BindlessHeap::Handle> bindless_handles {};

        PrismModelResidencyAssets() = default;
        PrismModelResidencyAssets(const PrismModelResidencyAssets&) = delete;
        PrismModelResidencyAssets(PrismModelResidencyAssets&& other) noexcept
            : name(std::move(other.name)),
              meta(std::move(other.meta)),
              loaded_data_opt(std::move(other.loaded_data_opt)),
              vertex_buffer_ssbo(std::exchange(other.vertex_buffer_ssbo, nullptr)),
              index_buffer_ssbo(std::exchange(other.index_buffer_ssbo, nullptr)),
              material_desc_ssbo(std::exchange(other.material_desc_ssbo, nullptr)),
              primitive_desc_ssbo(std::exchange(other.primitive_desc_ssbo, nullptr)),
              motion_desc_ssbo(std::exchange(other.motion_desc_ssbo, nullptr)),
              bindless_slot_start(std::exchange(other.bindless_slot_start, 0)),
              bindless_handles(std::move(other.bindless_handles)) {}
        NO_COPY_MOVE_ASSIGNOP(PrismModelResidencyAssets);

        std::vector<uint64_t> GetDrawableInstanceIds() const {
            std::vector<uint64_t> result(meta.instances.size());
            for (size_t i = 0; i < meta.instances.size(); ++i) {
                result[i] = meta.instances[i].id;
            }
            return result;
        }

        std::vector<uint64_t> GetDrawableLightIds() const {
            std::vector<uint64_t> result(meta.light_desc.size());
            for (size_t i = 0; i < meta.light_desc.size(); ++i) {
                result[i] = meta.light_desc[i].uid;
            }
            return result;
        }

        struct DrawInfo {
            uint32_t indices_offset;
            uint32_t indices_count;
            DrawConsts dc;
        };

        LightDesc GetDrawableLightDescOfInstance(uint64_t light_id) const {
            using LightType = PrismModelSerialize::PrismModelLightDesc::Type;
            for (const auto& light : meta.light_desc) {
                if (light.uid == light_id) {
                    LightDesc desc {
                        .color = { light.color[0], light.color[1], light.color[2] },
                        .intensity = light.intensity,
                        .direction = {},
                        .bindless_shadow_map_index = kInvalidU32,
                        .position = {},
                        .range = 0.0f,
                        .shadow_vp = {},
                        .shadow_bias = 0.0f,
                        .shadow_normal_bias = 0.0f,
                        .shadow_texel_size = 0.0f,
                        .inner_cone_angle = 0.0f,
                        .outer_cone_angle = 0.0f,
                        .type = static_cast<uint32_t>(light.type)
                    };
                    switch (light.type) {
                        case LightType::DIRECTIONAL_CAST:
                            desc.direction = { light.direction[0], light.direction[1], light.direction[2] };
                            break;
                        case LightType::POINT_CAST:
                            desc.position = { light.position[0], light.position[1], light.position[2] };
                            desc.range = light.range;
                            break;
                        case LightType::SPOT_CAST:
                            desc.direction = { light.direction[0], light.direction[1], light.direction[2] };
                            desc.position = { light.position[0], light.position[1], light.position[2] };
                            desc.range = light.range;
                            desc.inner_cone_angle = light.inner_cone_angle;
                            desc.outer_cone_angle = light.outer_cone_angle;
                            break;
                        default:
                            LFATAL("Unsupported light type {} for light id {} in model {}", static_cast<uint32_t>(light.type), light_id, name);
                    }
                    return desc;
                }
            }
            LFATAL("Cannot get drawable light desc by light id {}, light not exists in model {}", light_id, name);
            return {};
        }

        std::vector<DrawInfo> GetDrawableInfoOfInstance(uint64_t inst_id) {
            for (const auto& inst : meta.instances) {
                if (inst.id == inst_id) {
                    std::vector<DrawInfo> di(inst.primitives.size());
                    for (const auto [j, prim] : JointForEach(inst.primitives)) {
                        di[j].indices_offset = prim.indices_offset / static_cast<uint32_t>(sizeof(uint32_t));
                        di[j].indices_count = prim.indices_count;
                        di[j].dc.bindless_slot_start = static_cast<uint32_t>(bindless_slot_start);
                        di[j].dc.primitive_id = prim.primitive_id;
                        di[j].dc.light_count = static_cast<uint32_t>(meta.light_desc.size());
                    }
                    return di;
                }
            }
            LFATAL("Cannot get drawable info by instance id {}, instances not exists in model {}", inst_id, name);
            return {};
        }

        static uint64_t CalcMipSliceBytes(UniDataFormat fmt, uint32_t w, uint32_t h) {
            switch (fmt) {
                case UniDataFormat::BC4_UNORM:
                    return static_cast<uint64_t>(std::max(1u, (w + 3u) / 4u)) * std::max(1u, (h + 3u) / 4u) * 8ull;
                case UniDataFormat::BC5_UNORM:
                case UniDataFormat::BC7_UNORM:
                case UniDataFormat::BC7_UNORM_SRGB:
                    return static_cast<uint64_t>(std::max(1u, (w + 3u) / 4u)) * std::max(1u, (h + 3u) / 4u) * 16ull;
                case UniDataFormat::R16_FLOAT:
                    return static_cast<uint64_t>(w) * h * 2ull;
                case UniDataFormat::R32_FLOAT:
                case UniDataFormat::D32_FLOAT:
                case UniDataFormat::R8G8B8A8_UNORM:
                case UniDataFormat::R8G8B8A8_UNORM_SRGB:
                case UniDataFormat::R8G8B8A8_UINT:
                    return static_cast<uint64_t>(w) * h * 4ull;
                case UniDataFormat::R16G16B16A16_FLOAT:
                    return static_cast<uint64_t>(w) * h * 8ull;
                default:
                    LFATAL("Unsupported UniDataFormat {} in CalcMipSliceBytes", static_cast<uint32_t>(fmt));
                    return 0;
            }
        }

        void BindLoaded(BufferAllocator& alloc, ResidencyLoadAssets& load_assets) {
            meta.fs.get().clear();
            meta.fs.get().seekg(meta.data_offset, std::ios::beg);
            loaded_data_opt.emplace(meta, alloc);
            const std::string vertex_buffer_alias(std::format("{}/VertexBuffer", name));
            const std::string index_buffer_alias(std::format("{}/IndexBuffer", name));
            const std::string material_desc_ssbo_alias(std::format("{}/MaterialDesc", name));
            const std::string primitive_desc_ssbo_alias(std::format("{}/PrimitiveDesc", name));
            const std::string motion_desc_ssbo_alias(std::format("{}/MotionDesc", name));
            const std::string texture_alias_fmt(std::format("{}/Texture #{{}}", name));
            auto& instance_data = loaded_data_opt.value();
            meta.fs.get().read(reinterpret_cast<char*>(instance_data.model_buffer.Data()), meta.data_len);
            if (!meta.fs.get()) LFATAL("Failed reading binary data for model {}", name);
            load_assets.buffers.emplace_back(vertex_buffer_alias, instance_data.vertex_buffer_view, D3D12_RESOURCE_FLAG_NONE);
            load_assets.buffers.emplace_back(index_buffer_alias, instance_data.index_buffer_view, D3D12_RESOURCE_FLAG_NONE);
            load_assets.buffers.emplace_back(material_desc_ssbo_alias, instance_data.material_desc_buffer_view, D3D12_RESOURCE_FLAG_NONE);
            load_assets.buffers.emplace_back(primitive_desc_ssbo_alias, instance_data.primitive_desc_buffer_view, D3D12_RESOURCE_FLAG_NONE);
            load_assets.buffers.emplace_back(motion_desc_ssbo_alias, instance_data.motion_desc_buffer_view, D3D12_RESOURCE_FLAG_NONE);
            for (const auto [i, tex] : JointForEach(meta.image_desc)) {
                D3D12_RESOURCE_DESC desc = ResourceManager::Texture2DDesc(tex.width, tex.height, TranslateDataFormatD3D12(tex.format), tex.mip_count);
                std::vector<ByteBufferSpanView> mips;
                mips.reserve(tex.mip_count);
                const auto& full_tex_view = instance_data.images[i].buffer;
                uint64_t mip_offset = 0;
                for (uint16_t m = 0; m < tex.mip_count; ++m) {
                    const uint32_t mip_w = std::max(1u, tex.width >> m);
                    const uint32_t mip_h = std::max(1u, tex.height >> m);
                    const uint64_t mip_bytes = CalcMipSliceBytes(tex.format, mip_w, mip_h);
                    mips.push_back(full_tex_view.Subspan(mip_offset, mip_bytes));
                    mip_offset += mip_bytes;
                }
                load_assets.textures.emplace_back(std::vformat(texture_alias_fmt, std::make_format_args(i)), desc, std::move(mips));
            }
            load_assets.ready.store(true, std::memory_order_release);
        }

        void BindUploaded(const ResidencyUploadAssets& upload_assets) {
            if (upload_assets.ready) {
                loaded_data_opt.reset();
                vertex_buffer_ssbo = upload_assets.buffers[0];
                index_buffer_ssbo = upload_assets.buffers[1];
                material_desc_ssbo = upload_assets.buffers[2];
                primitive_desc_ssbo = upload_assets.buffers[3];
                motion_desc_ssbo = upload_assets.buffers[4];
                bindless_slot_start = upload_assets.bindless_base_slot;
                bindless_handles.resize(upload_assets.bindless_count);
                for (uint32_t i = 0; i < upload_assets.bindless_count; ++i) {
                    bindless_handles[i] = upload_assets.bindless_base_slot + i;
                }
            }
        }
    };

    class PrismModelLoader {
    public:
        struct Model {
            std::string name;
        };
    private:
        BufferAllocator& allocator_;


    public:
        PrismModelLoader(BufferAllocator& allocator) : allocator_(allocator) {}

        PrismModelResidencyAssets LoadModel(const std::string& path) {
            PrismModelResidencyAssets assets;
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

            PrismModelSerialize::PrismModelDesc model_desc;
            streaming_read(model_desc);
            if (std::memcmp(model_desc.magic, "PRISM", 6) != 0) {
                LFATAL("Failed to parse model {}: invalid PRISM magic header", path);
            }
            assets.name.assign(model_desc.name, strnlen(model_desc.name, sizeof(model_desc.name)));
            assets.meta.full_len = static_cast<uint32_t>(full_len);
            assets.meta.Init(model_desc);
            streaming_fetch_vector(assets.meta.image_desc);
            streaming_fetch_vector(assets.meta.sampler_desc);

            const uint64_t material_bytes = sizeof(MaterialDesc) * model_desc.material_desc_count;
            assets.meta.material_desc_buffer.construct(allocator_, material_bytes, material_bytes, material_bytes);
            if (material_bytes > 0) {
                in.read(reinterpret_cast<char*>(assets.meta.material_desc_buffer.get().Data()), static_cast<std::streamsize>(material_bytes));
                if (!in) LFATAL("Failed to parse model {}: failed reading material_desc", path);
            }

            streaming_fetch_vector(assets.meta.light_desc);
            streaming_fetch_vector(assets.meta.primitive_desc);
            streaming_fetch_vector(assets.meta.instance_desc);

            const uint64_t primitive_bytes = sizeof(PrimitiveDesc) * model_desc.drawable_primitive_count;
            const uint64_t motion_bytes = sizeof(MotionDesc) * model_desc.drawable_primitive_count;
            assets.meta.primitive_desc_buffer.construct(allocator_, primitive_bytes, primitive_bytes, primitive_bytes);
            assets.meta.motion_desc_buffer.construct(allocator_, motion_bytes, motion_bytes, motion_bytes);
            auto* dst_prims = reinterpret_cast<PrimitiveDesc*>(assets.meta.primitive_desc_buffer.get().Data());
            auto* dst_motions = reinterpret_cast<MotionDesc*>(assets.meta.motion_desc_buffer.get().Data());
            for (uint32_t i = 0; i < model_desc.drawable_primitive_count; ++i) {
                dst_prims[i] = assets.meta.primitive_desc[i].primitive_desc;
                dst_motions[i] = MotionDesc { .base_transform = assets.meta.primitive_desc[i].transform };
            }

            assets.meta.instances.resize(model_desc.drawable_instance_count);
            for (uint32_t current_prim_idx = 0, i = 0; i < model_desc.drawable_instance_count; ++i) {
                assets.meta.instances[i].id = assets.meta.instance_desc[i].instance_id;
                const uint32_t count = assets.meta.instance_desc[i].primitives_count;
                assets.meta.instances[i].primitives.resize(count);
                for (uint32_t j = 0; j < count; ++j) {
                    const uint32_t pid = current_prim_idx + j;
                    const auto& src = assets.meta.primitive_desc[pid];
                    assets.meta.instances[i].primitives[j] = {
                        .primitive_desc = src.primitive_desc,
                        .indices_offset = src.indices_offset,
                        .indices_count = src.indices_count,
                        .transform = src.transform,
                        .primitive_id = pid
                    };
                }
                current_prim_idx += count;
            }

            const auto pos = static_cast<uint64_t>(in.tellg());
            assets.meta.data_offset = static_cast<uint32_t>(pos);
            const auto data_len = full_len - pos;
            if (data_len != assets.meta.CalcDataLength()) {
                LFATAL("Failed to parse model {}: model data length is illegal. Calculated {} / Real {}", path, assets.meta.CalcDataLength(), data_len);
            }
            assets.meta.data_len = static_cast<uint32_t>(data_len);
            assets.meta.fs.construct(std::move(in));
            return assets;
        }


    };


}
