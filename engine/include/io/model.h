#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "alloc.h"
#include "buffer.h"
#include "image.h"
#include "../base.h"
#include "../utils.h"
#include "../thirdparty/json.hpp"

using nlohmann::json;

namespace Prism {
    struct ModelGLB {
        constexpr static uint32_t INVALID_OFFSET = 0xFFFFFFFFu;

        struct PrimitiveDesc {
            uint32_t pos_offset { INVALID_OFFSET };
            uint32_t normal_offset { INVALID_OFFSET };
            uint32_t tangent_offset { INVALID_OFFSET };
            uint32_t uv0_offset { INVALID_OFFSET };
            uint32_t uv1_offset { INVALID_OFFSET };
            uint32_t color0_offset { INVALID_OFFSET };
            uint32_t material_index { INVALID_OFFSET };
            uint32_t _pad[1] {};
        };

        static_assert(sizeof(PrimitiveDesc) == 32);

        struct Primitive {
            uint32_t index_offset {};
            uint32_t index_count {};
            uint32_t vertex_count {};
            uint32_t primitive_id {};
            int32_t material_index { -1 };
        };

        enum class AlphaMode : uint32_t {
            ALPHA_OPAQUE = 0,
            ALPHA_MASK = 1,
            ALPHA_BLEND = 2,
        };

        struct MaterialDesc {
            int32_t base_color_texture_index { -1 };
            int32_t base_color_texture_sampler_index { -1 };
            int32_t metallic_roughness_texture_index { -1 };
            int32_t metallic_roughness_texture_sampler_index { -1 };
            int32_t normal_texture_index { -1 };
            int32_t normal_texture_sampler_index { -1 };
            int32_t occlusion_texture_index { -1 };
            int32_t occlusion_texture_sampler_index { -1 };
            int32_t emissive_texture_index { -1 };
            int32_t emissive_texture_sampler_index { -1 };

            uint32_t base_color_texcoord_index { 0 };
            uint32_t metallic_roughness_texcoord_index { 0 };
            uint32_t normal_texcoord_index { 0 };
            uint32_t occlusion_texcoord_index { 0 };
            uint32_t emissive_texcoord_index { 0 };
            uint32_t alpha_mode { static_cast<uint32_t>(AlphaMode::ALPHA_OPAQUE) };

            float base_color_factor[4] { 1.0f, 1.0f, 1.0f, 1.0f };
            float emissive_factor[4] { 0.0f, 0.0f, 0.0f, 1.0f };

            float metallic_factor { 1.0f };
            float roughness_factor { 1.0f };
            float normal_scale { 1.0f };
            float occlusion_strength { 1.0f };

            float alpha_cutoff { 0.5f };
            uint32_t double_sided { 0 };
            uint32_t _pad[2] {};
        };

        static_assert(sizeof(MaterialDesc) == 128);

        struct SamplerDesc {
            enum class Filter : uint32_t {
                NEAREST = 9728,
                LINEAR = 9729,
                NEAREST_MIPMAP_NEAREST = 9984,
                LINEAR_MIPMAP_NEAREST = 9985,
                NEAREST_MIPMAP_LINEAR = 9986,
                LINEAR_MIPMAP_LINEAR = 9987,
            };

            enum class Wrap : uint32_t {
                REPEAT = 10497,
                CLAMP_TO_EDGE = 33071,
                MIRRORED_REPEAT = 33678,
            };

            Filter mag { Filter::LINEAR };
            Filter min { Filter::LINEAR_MIPMAP_LINEAR };
            Wrap wrap_s { Wrap::REPEAT };
            Wrap wrap_t { Wrap::REPEAT };
        };

        struct Mesh {
            std::string name;
            uint32_t first_primitive {};
            uint32_t primitive_count {};
        };

        struct Instance {
            std::string name;
            uint32_t mesh_index {};
            std::array<float, 16> world_matrix {};
        };

        std::string name;
        ByteBuffer vertex_buffer;
        ByteBuffer index_buffer;
        ByteBuffer primitive_desc_buffer;
        ByteBuffer material_desc_buffer;
        ByteBuffer transform_buffer;
        std::vector<PrimitiveDesc> primitive_descs;
        std::vector<Primitive> primitives;
        std::vector<MaterialDesc> material_descs;
        std::vector<std::string> material_names;
        std::vector<Image> images;
        std::vector<SamplerDesc> samplers;
        std::vector<Mesh> meshes;
        std::vector<Instance> instances;
    };

    struct ModelGLBContext {
        struct Scene {
            std::string name;
            std::vector<uint64_t> nodes;
        };

        struct Node {
            enum class TransformType {
                TRS,
                MATRIX,
            };

            struct TransformTRSFloats {
                float translation[3];
                float rotation[4];
                float scale[3];
            };

            struct TransformTRSMatrix {
                float mat[16];
            };

            std::string name;
            int64_t camera;
            int64_t mesh;
            TransformType transform_type;
            union {
                TransformTRSFloats floats;
                TransformTRSMatrix matrix;
            } transform;
            std::vector<uint64_t> children;
        };

        struct Mesh {
            struct Primitive {
                struct Attribute {
                    std::string semantic;
                    int64_t index;
                };
                std::vector<Attribute> attributes;
                int64_t indices;
                int64_t material;
                int64_t mode;
            };
            std::string name;
            std::vector<Primitive> primitives;
        };

        struct Material {
            struct TextureRef {
                int32_t texture_index { -1 };
                uint32_t texcoord_index { 0 };
            };

            std::string name;
            TextureRef base_color_texture {};
            TextureRef metallic_roughness_texture {};
            TextureRef normal_texture {};
            TextureRef occlusion_texture {};
            TextureRef emissive_texture {};

            float base_color_factor[4] { 1.0f, 1.0f, 1.0f, 1.0f };
            float emissive_factor[3] { 0.0f, 0.0f, 0.0f };
            float emissive_strength { 1.0f };
            float metallic_factor { 1.0f };
            float roughness_factor { 1.0f };
            float normal_scale { 1.0f };
            float occlusion_strength { 1.0f };
            ModelGLB::AlphaMode alpha_mode { ModelGLB::AlphaMode::ALPHA_OPAQUE };
            float alpha_cutoff { 0.5f };
            bool double_sided { false };
        };

        struct Texture {
            int32_t image_index { -1 };
            int32_t sampler_index { -1 };
        };

        enum class Texture2DMimeType {
            JPEG,
            PNG,
        };

        struct Image {
            Texture2DMimeType mime_type;
            int32_t buffer_view_index { -1 };
        };

        using Sampler = ModelGLB::SamplerDesc;

        struct BufferView {
            int64_t buffer_index;
            int64_t buffer_offset;
            int64_t buffer_length;
            int64_t byte_stride;
            int64_t target;
        };

        struct Accessor {
            enum class ComponentType {
                BYTE = 5120,
                UNSIGNED_BYTE = 5121,
                SHORT = 5122,
                UNSIGNED_SHORT = 5123,
                UNSIGNED_INT = 5125,
                FLOAT = 5126,
            };

            int64_t buffer_view_index;
            int64_t byte_offset;
            ComponentType component_type;
            bool normalized;
            int64_t count;
            std::string type;
        };

        int64_t default_scene;
        std::vector<Scene> scenes;
        std::vector<Node> nodes;
        std::vector<Mesh> meshes;
        std::vector<Material> materials;
        std::vector<Texture> textures;
        std::vector<Image> images;
        std::vector<Sampler> samplers;
        std::vector<Accessor> accessors;
        std::vector<BufferView> buffer_views;
    };

    struct GLBHeader {
        uint32_t magic;
        uint32_t version;
        uint32_t length;

        bool validate() const {
            return magic == 0x46546C67 && version == 0x02;
        }
    };

    struct GLBChunkHeader {
        constexpr static uint32_t JSON_CHUNK_TYPE = 0x4E4F534A;
        constexpr static uint32_t BIN_CHUNK_TYPE = 0x004E4942;

        uint32_t chunk_length;
        uint32_t chunk_type;
    };

    class ModelLoader {
        using ComponentType = ModelGLBContext::Accessor::ComponentType;
        TLSFAllocator<HeapAllocator>& tlsf_allocator_;
        ImageLoader& image_loader_;

        constexpr static uint64_t AlignUp(uint64_t value, uint64_t align) noexcept {
            return (value + align - 1) & ~(align - 1);
        }

        constexpr static uint32_t ComponentByteSize(ComponentType type) noexcept {
            switch (type) {
                case ComponentType::BYTE:
                case ComponentType::UNSIGNED_BYTE: return 1;
                case ComponentType::SHORT:
                case ComponentType::UNSIGNED_SHORT: return 2;
                case ComponentType::UNSIGNED_INT:
                case ComponentType::FLOAT: return 4;
            }
            return 0;
        }

        static uint32_t AccessorComponentCount(std::string_view type) {
            if (type == "SCALAR") return 1;
            if (type == "VEC2") return 2;
            if (type == "VEC3") return 3;
            if (type == "VEC4") return 4;
            if (type == "MAT2") return 4;
            if (type == "MAT3") return 9;
            if (type == "MAT4") return 16;
            LFATAL("Unrecognized GLB Accessor type: {}", type);
            return 0;
        }

        static int64_t FindAttribute(const ModelGLBContext::Mesh::Primitive& prim, std::string_view semantic) {
            for (const auto& attr : prim.attributes) if (attr.semantic == semantic) return attr.index;
            return -1;
        }

        static float ReadFloatComponent(const uint8_t* p, ComponentType type, bool normalized) {
            switch (type) {
                case ComponentType::FLOAT: {
                    float v;
                    std::memcpy(&v, p, sizeof(float));
                    return v;
                }
                case ComponentType::UNSIGNED_BYTE: {
                    uint8_t v = *p;
                    return normalized ? static_cast<float>(v) / 255.0f : static_cast<float>(v);
                }
                case ComponentType::BYTE: {
                    int8_t v = static_cast<int8_t>(*p);
                    return normalized ? std::max(static_cast<float>(v) / 127.0f, -1.0f) : static_cast<float>(v);
                }
                case ComponentType::UNSIGNED_SHORT: {
                    uint16_t v;
                    std::memcpy(&v, p, sizeof(uint16_t));
                    return normalized ? static_cast<float>(v) / 65535.0f : static_cast<float>(v);
                }
                case ComponentType::SHORT: {
                    int16_t v;
                    std::memcpy(&v, p, sizeof(int16_t));
                    return normalized ? std::max(static_cast<float>(v) / 32767.0f, -1.0f) : static_cast<float>(v);
                }
                case ComponentType::UNSIGNED_INT: {
                    uint32_t v;
                    std::memcpy(&v, p, sizeof(uint32_t));
                    return static_cast<float>(v);
                }
            }
            return 0.0f;
        }

        static void PackFloatAttribute(
            const ModelGLBContext& ctx, const uint8_t* bin_data, uint64_t bin_len,
            int64_t accessor_idx, float* dst, uint32_t dst_comps, float pad_value = 0.0f
        ) {
            const auto& acc = ctx.accessors[accessor_idx];
            if (acc.buffer_view_index < 0 || static_cast<size_t>(acc.buffer_view_index) >= ctx.buffer_views.size()) {
                LFATAL("GLB accessor {} has invalid bufferView {}", accessor_idx, acc.buffer_view_index);
            }
            const auto& bv = ctx.buffer_views[acc.buffer_view_index];
            const uint32_t src_comps = AccessorComponentCount(acc.type);
            const uint32_t comp_bytes = ComponentByteSize(acc.component_type);
            const uint32_t elem_bytes = src_comps * comp_bytes;
            const uint64_t stride = bv.byte_stride > 0 ? static_cast<uint64_t>(bv.byte_stride) : elem_bytes;
            const uint64_t base_offset = static_cast<uint64_t>(bv.buffer_offset + acc.byte_offset);
            const uint64_t count = static_cast<uint64_t>(acc.count);
            if (count == 0) return;
            if (base_offset + (count - 1) * stride + elem_bytes > bin_len) {
                LFATAL("GLB accessor {} out of binary chunk bounds", accessor_idx);
            }
            const uint8_t* src = bin_data + base_offset;
            if (acc.component_type == ComponentType::FLOAT && src_comps == dst_comps && stride == elem_bytes) {
                std::memcpy(dst, src, count * elem_bytes);
                return;
            }
            const uint32_t copy_comps = std::min(src_comps, dst_comps);
            for (uint64_t i = 0; i < count; ++i) {
                const uint8_t* elem = src + i * stride;
                float* out = dst + i * dst_comps;
                for (uint32_t c = 0; c < copy_comps; ++c) {
                    out[c] = ReadFloatComponent(elem + c * comp_bytes, acc.component_type, acc.normalized);
                }
                for (uint32_t c = copy_comps; c < dst_comps; ++c) out[c] = pad_value;
            }
        }

        static void PackIndices(
            const ModelGLBContext& ctx, const uint8_t* bin_data, uint64_t bin_len,
            int64_t accessor_idx, uint32_t vertex_count, uint32_t* dst
        ) {
            if (accessor_idx < 0) {
                for (uint32_t i = 0; i < vertex_count; ++i) dst[i] = i;
                return;
            }
            const auto& acc = ctx.accessors[accessor_idx];
            if (acc.buffer_view_index < 0 || static_cast<size_t>(acc.buffer_view_index) >= ctx.buffer_views.size()) {
                LFATAL("GLB index accessor {} has invalid bufferView {}", accessor_idx, acc.buffer_view_index);
            }
            const auto& bv = ctx.buffer_views[acc.buffer_view_index];
            const uint32_t comp_bytes = ComponentByteSize(acc.component_type);
            const uint64_t stride = bv.byte_stride > 0 ? static_cast<uint64_t>(bv.byte_stride) : comp_bytes;
            const uint64_t base_offset = static_cast<uint64_t>(bv.buffer_offset + acc.byte_offset);
            const uint64_t count = static_cast<uint64_t>(acc.count);
            if (count == 0) return;
            if (base_offset + (count - 1) * stride + comp_bytes > bin_len) {
                LFATAL("GLB index accessor {} out of binary chunk bounds", accessor_idx);
            }
            const uint8_t* src = bin_data + base_offset;
            if (acc.component_type == ComponentType::UNSIGNED_INT && stride == sizeof(uint32_t)) {
                std::memcpy(dst, src, count * sizeof(uint32_t));
                return;
            }
            for (uint64_t i = 0; i < count; ++i) {
                const uint8_t* p = src + i * stride;
                if (acc.component_type == ComponentType::UNSIGNED_SHORT) {
                    uint16_t v;
                    std::memcpy(&v, p, sizeof(uint16_t));
                    dst[i] = v;
                } else if (acc.component_type == ComponentType::UNSIGNED_BYTE) {
                    dst[i] = *p;
                } else if (acc.component_type == ComponentType::UNSIGNED_INT) {
                    std::memcpy(&dst[i], p, sizeof(uint32_t));
                } else {
                    LFATAL("Unsupported GLB index component type in accessor {}", accessor_idx);
                }
            }
        }

        constexpr static std::array<float, 16> IdentityMat4() noexcept {
            return {
                1.0f, 0.0f, 0.0f, 0.0f,
                0.0f, 1.0f, 0.0f, 0.0f,
                0.0f, 0.0f, 1.0f, 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f
            };
        }

        static std::array<float, 16> MulMat4(const std::array<float, 16>& a, const std::array<float, 16>& b) noexcept {
            std::array<float, 16> c {};
            for (uint32_t col = 0; col < 4; ++col) {
                for (uint32_t row = 0; row < 4; ++row) {
                    c[col * 4 + row] =
                        a[0 * 4 + row] * b[col * 4 + 0] +
                        a[1 * 4 + row] * b[col * 4 + 1] +
                        a[2 * 4 + row] * b[col * 4 + 2] +
                        a[3 * 4 + row] * b[col * 4 + 3];
                }
            }
            return c;
        }

        static std::array<float, 16> MakeLocalMatrix(const ModelGLBContext::Node &node) noexcept {
            if (node.transform_type == ModelGLBContext::Node::TransformType::MATRIX) {
                std::array<float, 16> m{};
                std::memcpy(m.data(), node.transform.matrix.mat, sizeof(m));
                return m;
            }
            const auto &t = node.transform.floats.translation;
            const auto &q = node.transform.floats.rotation;
            const auto &s = node.transform.floats.scale;
            const float x = q[0], y = q[1], z = q[2], w = q[3];
            const float xx = x * x, yy = y * y, zz = z * z;
            const float xy = x * y, xz = x * z, yz = y * z;
            const float wx = w * x, wy = w * y, wz = w * z;
            return {
                (1.0f - 2.0f * (yy + zz)) * s[0], (2.0f * (xy + wz)) * s[0], (2.0f * (xz - wy)) * s[0], 0.0f,
                (2.0f * (xy - wz)) * s[1], (1.0f - 2.0f * (xx + zz)) * s[1], (2.0f * (yz + wx)) * s[1], 0.0f,
                (2.0f * (xz + wy)) * s[2], (2.0f * (yz - wx)) * s[2], (1.0f - 2.0f * (xx + yy)) * s[2], 0.0f,
                t[0], t[1], t[2], 1.0f
            };
        }

        static void TraverseNode(
            const ModelGLBContext& ctx, uint64_t node_idx,
            const std::array<float, 16>& parent_world,
            std::vector<ModelGLB::Instance>& instances
        ) {
            const auto& node = ctx.nodes[node_idx];
            const auto world = MulMat4(parent_world, MakeLocalMatrix(node));
            if (node.mesh >= 0 && static_cast<size_t>(node.mesh) < ctx.meshes.size()) {
                instances.push_back({
                    .name = node.name,
                    .mesh_index = static_cast<uint32_t>(node.mesh),
                    .world_matrix = world
                });
            }
            for (uint64_t child : node.children) TraverseNode(ctx, child, world, instances);
        }

        static ModelGLBContext BuildGLBContext(const json& chunk_json, const std::string& path) {
            ModelGLBContext context {};
            context.default_scene = chunk_json.value<int64_t>("scene", -1);
            if (chunk_json.contains("bufferViews")) {
                const auto& j_bvs = chunk_json["bufferViews"];
                context.buffer_views.reserve(j_bvs.size());
                for (const auto& bv : j_bvs) {
                    if (!bv.contains("buffer") || !bv.contains("byteLength"))
                        LFATAL("Error while calling ModelLoader::LoadGLB: bufferViews missing required fields while loading model {}", path);
                    context.buffer_views.push_back({
                        .buffer_index = bv["buffer"].get<int64_t>(),
                        .buffer_offset = bv.value<int64_t>("byteOffset", 0),
                        .buffer_length = bv["byteLength"].get<int64_t>(),
                        .byte_stride = bv.value<int64_t>("byteStride", 0),
                        .target = bv.value<int64_t>("target", -1)
                    });
                }
            }
            if (chunk_json.contains("accessors")) {
                const auto& j_accs = chunk_json["accessors"];
                context.accessors.reserve(j_accs.size());
                for (const auto& acc : j_accs) {
                    if (!acc.contains("componentType") || !acc.contains("count") || !acc.contains("type"))
                        LFATAL("Error while calling ModelLoader::LoadGLB: accessors missing required fields while loading model {}", path);
                    context.accessors.push_back({
                        .buffer_view_index = acc.value<int64_t>("bufferView", -1),
                        .byte_offset = acc.value<int64_t>("byteOffset", 0),
                        .component_type = static_cast<ComponentType>(acc["componentType"].get<int32_t>()),
                        .normalized = acc.value<bool>("normalized", false),
                        .count = acc["count"].get<int64_t>(),
                        .type = acc["type"].get<std::string>()
                    });
                }
            }
            if (chunk_json.contains("meshes")) {
                const auto& j_meshes = chunk_json["meshes"];
                context.meshes.reserve(j_meshes.size());
                for (const auto& m : j_meshes) {
                    if (!m.contains("primitives"))
                        LFATAL("Error while calling ModelLoader::LoadGLB: meshes missing primitives field while loading model {}", path);
                    ModelGLBContext::Mesh mesh {
                        .name = m.value<std::string>("name", ""),
                        .primitives = {}
                    };
                    const auto& j_prims = m["primitives"];
                    mesh.primitives.reserve(j_prims.size());
                    for (const auto& p : j_prims) {
                        if (!p.contains("attributes"))
                            LFATAL("Error while calling ModelLoader::LoadGLB: mesh primitive missing attributes field while loading model {}", path);
                        ModelGLBContext::Mesh::Primitive prim {
                            .attributes = {},
                            .indices = p.value<int64_t>("indices", -1),
                            .material = p.value<int64_t>("material", -1),
                            .mode = p.value<int64_t>("mode", 4)
                        };
                        const auto& j_attrs = p["attributes"];
                        prim.attributes.reserve(j_attrs.size());
                        for (const auto& [semantic, accessor_idx] : j_attrs.items()) {
                            prim.attributes.push_back({
                                .semantic = semantic,
                                .index = accessor_idx.get<int64_t>()
                            });
                        }
                        mesh.primitives.push_back(std::move(prim));
                    }
                    context.meshes.push_back(std::move(mesh));
                }
            }
            auto read_floats = [&](const json& arr, float* dst, size_t n, const char* field) {
                if (!arr.is_array() || arr.size() != n)
                    LFATAL("Error while calling ModelLoader::LoadGLB: {} must have {} elements while loading model {}", field, n, path);
                for (size_t i = 0; i < n; ++i) dst[i] = arr[i].get<float>();
            };
            if (chunk_json.contains("images")) {
                const auto& j_imgs = chunk_json["images"];
                context.images.reserve(j_imgs.size());
                for (const auto& img : j_imgs) {
                    if (!img.contains("bufferView") || !img.contains("mimeType"))
                        LFATAL("Error while calling ModelLoader::LoadGLB: image missing bufferView or mimeType while loading model {}", path);
                    const auto mime = img["mimeType"].get<std::string>();
                    ModelGLBContext::Texture2DMimeType mime_type {};
                    if (mime == "image/jpeg" || mime == "image/jpg") mime_type = ModelGLBContext::Texture2DMimeType::JPEG;
                    else if (mime == "image/png") mime_type = ModelGLBContext::Texture2DMimeType::PNG;
                    else LFATAL("Error while calling ModelLoader::LoadGLB: unsupported image mimeType '{}' while loading model {}", mime, path);
                    context.images.push_back({
                        .mime_type = mime_type,
                        .buffer_view_index = img["bufferView"].get<int32_t>()
                    });
                }
            }
            if (chunk_json.contains("samplers")) {
                const auto& j_samps = chunk_json["samplers"];
                context.samplers.reserve(j_samps.size());
                for (const auto& s : j_samps) {
                    context.samplers.push_back({
                        .mag = static_cast<ModelGLB::SamplerDesc::Filter>(s.value<uint32_t>("magFilter", static_cast<uint32_t>(ModelGLB::SamplerDesc::Filter::LINEAR))),
                        .min = static_cast<ModelGLB::SamplerDesc::Filter>(s.value<uint32_t>("minFilter", static_cast<uint32_t>(ModelGLB::SamplerDesc::Filter::LINEAR_MIPMAP_LINEAR))),
                        .wrap_s = static_cast<ModelGLB::SamplerDesc::Wrap>(s.value<uint32_t>("wrapS", static_cast<uint32_t>(ModelGLB::SamplerDesc::Wrap::REPEAT))),
                        .wrap_t = static_cast<ModelGLB::SamplerDesc::Wrap>(s.value<uint32_t>("wrapT", static_cast<uint32_t>(ModelGLB::SamplerDesc::Wrap::REPEAT)))
                    });
                }
            }
            if (chunk_json.contains("textures")) {
                const auto& j_texs = chunk_json["textures"];
                context.textures.reserve(j_texs.size());
                for (const auto& t : j_texs) {
                    context.textures.push_back({
                        .image_index = t.value<int32_t>("source", -1),
                        .sampler_index = t.value<int32_t>("sampler", -1)
                    });
                }
            }
            if (chunk_json.contains("materials")) {
                const auto& j_mats = chunk_json["materials"];
                context.materials.reserve(j_mats.size());
                auto read_tex_ref = [](const json& obj) -> ModelGLBContext::Material::TextureRef {
                    return {
                        .texture_index = obj.value<int32_t>("index", -1),
                        .texcoord_index = obj.value<uint32_t>("texCoord", 0)
                    };
                };
                for (const auto& m : j_mats) {
                    ModelGLBContext::Material mat {};
                    mat.name = m.value<std::string>("name", "");
                    mat.double_sided = m.value<bool>("doubleSided", false);
                    mat.alpha_cutoff = m.value<float>("alphaCutoff", 0.5f);
                    const auto alpha_str = m.value<std::string>("alphaMode", "OPAQUE");
                    if (alpha_str == "MASK") mat.alpha_mode = ModelGLB::AlphaMode::ALPHA_MASK;
                    else if (alpha_str == "BLEND") mat.alpha_mode = ModelGLB::AlphaMode::ALPHA_BLEND;
                    else mat.alpha_mode = ModelGLB::AlphaMode::ALPHA_OPAQUE;
                    if (m.contains("pbrMetallicRoughness")) {
                        const auto& pbr = m["pbrMetallicRoughness"];
                        if (pbr.contains("baseColorFactor")) read_floats(pbr["baseColorFactor"], mat.base_color_factor, 4, "baseColorFactor");
                        mat.metallic_factor = pbr.value<float>("metallicFactor", 1.0f);
                        mat.roughness_factor = pbr.value<float>("roughnessFactor", 1.0f);
                        if (pbr.contains("baseColorTexture")) mat.base_color_texture = read_tex_ref(pbr["baseColorTexture"]);
                        if (pbr.contains("metallicRoughnessTexture")) mat.metallic_roughness_texture = read_tex_ref(pbr["metallicRoughnessTexture"]);
                    }
                    if (m.contains("normalTexture")) {
                        const auto& nt = m["normalTexture"];
                        mat.normal_texture = read_tex_ref(nt);
                        mat.normal_scale = nt.value<float>("scale", 1.0f);
                    }
                    if (m.contains("occlusionTexture")) {
                        const auto& ot = m["occlusionTexture"];
                        mat.occlusion_texture = read_tex_ref(ot);
                        mat.occlusion_strength = ot.value<float>("strength", 1.0f);
                    }
                    if (m.contains("emissiveTexture")) mat.emissive_texture = read_tex_ref(m["emissiveTexture"]);
                    if (m.contains("emissiveFactor")) read_floats(m["emissiveFactor"], mat.emissive_factor, 3, "emissiveFactor");
                    if (m.contains("extensions") && m["extensions"].contains("KHR_materials_emissive_strength"))
                        mat.emissive_strength = m["extensions"]["KHR_materials_emissive_strength"].value<float>("emissiveStrength", 1.0f);
                    context.materials.push_back(std::move(mat));
                }
            }
            if (chunk_json.contains("nodes")) {
                const auto& j_nodes = chunk_json["nodes"];
                context.nodes.reserve(j_nodes.size());
                for (const auto& n : j_nodes) {
                    const bool has_matrix = n.contains("matrix");
                    const bool has_trs = n.contains("translation") || n.contains("rotation") || n.contains("scale");
                    if (has_matrix && has_trs)
                        LFATAL("Error while calling ModelLoader::LoadGLB: node cannot define both matrix and TRS while loading model {}", path);
                    ModelGLBContext::Node node {
                        .name = n.value<std::string>("name", ""),
                        .camera = n.value<int64_t>("camera", -1),
                        .mesh = n.value<int64_t>("mesh", -1),
                        .transform_type = has_matrix ? ModelGLBContext::Node::TransformType::MATRIX : ModelGLBContext::Node::TransformType::TRS,
                        .transform = {},
                        .children = n.contains("children") ? n["children"].get<std::vector<uint64_t>>() : std::vector<uint64_t>{}
                    };
                    if (has_matrix) {
                        node.transform.matrix = {};
                        read_floats(n["matrix"], node.transform.matrix.mat, 16, "matrix");
                    } else {
                        node.transform.floats = {
                            .translation = { 0.0f, 0.0f, 0.0f },
                            .rotation = { 0.0f, 0.0f, 0.0f, 1.0f },
                            .scale = { 1.0f, 1.0f, 1.0f }
                        };
                        if (n.contains("translation")) read_floats(n["translation"], node.transform.floats.translation, 3, "translation");
                        if (n.contains("rotation")) read_floats(n["rotation"], node.transform.floats.rotation, 4, "rotation");
                        if (n.contains("scale")) read_floats(n["scale"], node.transform.floats.scale, 3, "scale");
                    }
                    context.nodes.push_back(std::move(node));
                }
            }
            if (chunk_json.contains("scenes")) {
                const auto& j_scenes = chunk_json["scenes"];
                context.scenes.reserve(j_scenes.size());
                for (const auto& sc : j_scenes) {
                    context.scenes.push_back({
                        .name = sc.value<std::string>("name", ""),
                        .nodes = sc.contains("nodes") ? sc["nodes"].get<std::vector<uint64_t>>() : std::vector<uint64_t>{}
                    });
                }
            }
            return context;
        }

        ByteBuffer AllocateSizedBuffer(uint64_t bytes) {
            const uint64_t alloc_bytes = std::max<uint64_t>(bytes, 16);
            ByteBuffer buf(tlsf_allocator_, alloc_bytes, alloc_bytes);
            if (bytes < alloc_bytes) std::memset(buf.Data(), 0, alloc_bytes);
            return buf;
        }

    public:
        ModelLoader(TLSFAllocator<HeapAllocator>& tlsf_allocator, ImageLoader& image_loader)
            : tlsf_allocator_(tlsf_allocator), image_loader_(image_loader) {}

        ModelGLB LoadGLB(const std::string& path) {
            auto file_buf = ReadFileIntoBuffer(tlsf_allocator_, path);
            if (!file_buf) LFATAL("Error while calling ModelLoader::LoadGLB: request model {} not exists", path);
            ByteBufferInputStreamView view(file_buf.value());
            GLBHeader header;
            if (!view.Fetch(header) || !header.validate())
                LFATAL("Error while calling ModelLoader::LoadGLB: request model {} header is illegal", path);
            LDEBUG("Loading GLB Model '{}' (version {}, {} bytes)", path, header.version, header.length);

            GLBChunkHeader json_chunk_header;
            if (!view.Fetch(json_chunk_header) || json_chunk_header.chunk_type != GLBChunkHeader::JSON_CHUNK_TYPE)
                LFATAL("Error while calling ModelLoader::LoadGLB: request model {} must have valid json chunk", path);
            std::string json_str(json_chunk_header.chunk_length, 0x00);
            if (!view.Read(json_str.data(), json_chunk_header.chunk_length, view.ReadPosition()))
                LFATAL("Error while calling ModelLoader::LoadGLB: request model {} json chunk out of bounds", path);
            json chunk_json = json::parse(json_str);
            view.ReadPosition() += json_chunk_header.chunk_length;

            GLBChunkHeader bin_chunk_header;
            if (!view.Fetch(bin_chunk_header) || bin_chunk_header.chunk_type != GLBChunkHeader::BIN_CHUNK_TYPE)
                LFATAL("Error while calling ModelLoader::LoadGLB: request model {} must have valid binary chunk", path);
            if (view.ReadPosition() + bin_chunk_header.chunk_length > view.GetLimit())
                LFATAL("Error while calling ModelLoader::LoadGLB: request model {} binary chunk out of bounds", path);
            const uint8_t* bin_data = file_buf.value().Data() + view.ReadPosition();
            const uint64_t bin_len = bin_chunk_header.chunk_length;

            ModelGLBContext ctx = BuildGLBContext(chunk_json, path);

            struct PackTask {
                int64_t pos_acc { -1 };
                int64_t normal_acc { -1 };
                int64_t tangent_acc { -1 };
                int64_t uv0_acc { -1 };
                int64_t uv1_acc { -1 };
                int64_t color0_acc { -1 };
                int64_t indices_acc { -1 };
                uint32_t vertex_count {};
                uint32_t index_offset {};
                uint32_t primitive_id {};
            };

            std::vector<ModelGLB::PrimitiveDesc> primitive_descs;
            std::vector<ModelGLB::Primitive> primitives;
            std::vector<ModelGLB::Mesh> meshes;
            std::vector<PackTask> tasks;
            meshes.reserve(ctx.meshes.size());

            uint64_t total_vertex_bytes = 0;
            uint64_t total_indices = 0;

            auto alloc_stream = [&](uint64_t bytes) -> uint32_t {
                total_vertex_bytes = AlignUp(total_vertex_bytes, 16);
                const uint32_t offset = static_cast<uint32_t>(total_vertex_bytes);
                total_vertex_bytes += bytes;
                return offset;
            };

            for (const auto& src_mesh : ctx.meshes) {
                const uint32_t first_prim = static_cast<uint32_t>(primitives.size());
                for (const auto& src_prim : src_mesh.primitives) {
                    if (src_prim.mode != 4) {
                        LWARN("Skipping non-TRIANGLES primitive (mode {}) in model '{}'", src_prim.mode, path);
                        continue;
                    }
                    const int64_t pos_acc = FindAttribute(src_prim, "POSITION");
                    if (pos_acc < 0) LFATAL("GLB primitive in model '{}' missing required POSITION attribute", path);
                    const uint32_t vcount = static_cast<uint32_t>(ctx.accessors[pos_acc].count);
                    const uint32_t icount = src_prim.indices >= 0
                        ? static_cast<uint32_t>(ctx.accessors[src_prim.indices].count)
                        : vcount;

                    const int64_t normal_acc = FindAttribute(src_prim, "NORMAL");
                    const int64_t tangent_acc = FindAttribute(src_prim, "TANGENT");
                    const int64_t uv0_acc = FindAttribute(src_prim, "TEXCOORD_0");
                    const int64_t uv1_acc = FindAttribute(src_prim, "TEXCOORD_1");
                    const int64_t color0_acc = FindAttribute(src_prim, "COLOR_0");

                    ModelGLB::PrimitiveDesc desc {
                        .pos_offset = alloc_stream(static_cast<uint64_t>(vcount) * 12),
                        .normal_offset = normal_acc >= 0 ? alloc_stream(static_cast<uint64_t>(vcount) * 12) : ModelGLB::INVALID_OFFSET,
                        .tangent_offset = tangent_acc >= 0 ? alloc_stream(static_cast<uint64_t>(vcount) * 16) : ModelGLB::INVALID_OFFSET,
                        .uv0_offset = uv0_acc >= 0 ? alloc_stream(static_cast<uint64_t>(vcount) * 8) : ModelGLB::INVALID_OFFSET,
                        .uv1_offset = uv1_acc >= 0 ? alloc_stream(static_cast<uint64_t>(vcount) * 8) : ModelGLB::INVALID_OFFSET,
                        .color0_offset = color0_acc >= 0 ? alloc_stream(static_cast<uint64_t>(vcount) * 16) : ModelGLB::INVALID_OFFSET,
                        .material_index = src_prim.material >= 0 ? static_cast<uint32_t>(src_prim.material) : ModelGLB::INVALID_OFFSET
                    };
                    const uint32_t prim_id = static_cast<uint32_t>(primitive_descs.size());
                    const uint32_t index_offset = static_cast<uint32_t>(total_indices);
                    total_indices += icount;

                    primitive_descs.push_back(desc);
                    primitives.push_back({
                        .index_offset = index_offset,
                        .index_count = icount,
                        .vertex_count = vcount,
                        .primitive_id = prim_id,
                        .material_index = static_cast<int32_t>(src_prim.material)
                    });
                    tasks.push_back({
                        .pos_acc = pos_acc,
                        .normal_acc = normal_acc,
                        .tangent_acc = tangent_acc,
                        .uv0_acc = uv0_acc,
                        .uv1_acc = uv1_acc,
                        .color0_acc = color0_acc,
                        .indices_acc = src_prim.indices,
                        .vertex_count = vcount,
                        .index_offset = index_offset,
                        .primitive_id = prim_id
                    });
                }
                meshes.push_back({
                    .name = src_mesh.name,
                    .first_primitive = first_prim,
                    .primitive_count = static_cast<uint32_t>(primitives.size()) - first_prim
                });
            }

            ByteBuffer vertex_buffer = AllocateSizedBuffer(AlignUp(total_vertex_bytes, 16));
            ByteBuffer index_buffer = AllocateSizedBuffer(total_indices * sizeof(uint32_t));
            auto* vbase = vertex_buffer.Data();
            auto* ibase = reinterpret_cast<uint32_t*>(index_buffer.Data());

            for (const auto& t : tasks) {
                const auto& d = primitive_descs[t.primitive_id];
                PackFloatAttribute(ctx, bin_data, bin_len, t.pos_acc, reinterpret_cast<float*>(vbase + d.pos_offset), 3);
                if (t.normal_acc >= 0) PackFloatAttribute(ctx, bin_data, bin_len, t.normal_acc, reinterpret_cast<float*>(vbase + d.normal_offset), 3);
                if (t.tangent_acc >= 0) PackFloatAttribute(ctx, bin_data, bin_len, t.tangent_acc, reinterpret_cast<float*>(vbase + d.tangent_offset), 4, 1.0f);
                if (t.uv0_acc >= 0) PackFloatAttribute(ctx, bin_data, bin_len, t.uv0_acc, reinterpret_cast<float*>(vbase + d.uv0_offset), 2);
                if (t.uv1_acc >= 0) PackFloatAttribute(ctx, bin_data, bin_len, t.uv1_acc, reinterpret_cast<float*>(vbase + d.uv1_offset), 2);
                if (t.color0_acc >= 0) PackFloatAttribute(ctx, bin_data, bin_len, t.color0_acc, reinterpret_cast<float*>(vbase + d.color0_offset), 4, 1.0f);
                PackIndices(ctx, bin_data, bin_len, t.indices_acc, t.vertex_count, ibase + t.index_offset);
            }

            ByteBuffer primitive_desc_buffer = AllocateSizedBuffer(primitive_descs.size() * sizeof(ModelGLB::PrimitiveDesc));
            if (!primitive_descs.empty()) {
                std::memcpy(primitive_desc_buffer.Data(), primitive_descs.data(), primitive_descs.size() * sizeof(ModelGLB::PrimitiveDesc));
            }

            std::vector<ModelGLB::MaterialDesc> material_descs;
            std::vector<std::string> material_names;
            std::vector<uint8_t> image_usage(ctx.images.size(), 0); // bit0: linear, bit1: sRGB
            material_descs.reserve(ctx.materials.size());
            material_names.reserve(ctx.materials.size());

            auto resolve_tex = [&](const ModelGLBContext::Material::TextureRef& ref, bool is_srgb,
                                   int32_t& out_img, int32_t& out_samp, uint32_t& out_uv) {
                if (ref.texture_index < 0) return;
                if (static_cast<size_t>(ref.texture_index) >= ctx.textures.size())
                    LFATAL("GLB material texture index {} out of bounds in model '{}'", ref.texture_index, path);
                const auto& tex = ctx.textures[ref.texture_index];
                if (tex.image_index < 0 || static_cast<size_t>(tex.image_index) >= ctx.images.size())
                    LFATAL("GLB texture {} image index {} out of bounds in model '{}'", ref.texture_index, tex.image_index, path);
                out_img = tex.image_index;
                out_samp = (tex.sampler_index >= 0 && static_cast<size_t>(tex.sampler_index) < ctx.samplers.size()) ? tex.sampler_index : -1;
                if (ref.texcoord_index >= 2) {
                    LWARN("GLB material references TEXCOORD_{} (only 0/1 supported) in model '{}', falling back to 0", ref.texcoord_index, path);
                    out_uv = 0;
                } else {
                    out_uv = ref.texcoord_index;
                }
                image_usage[tex.image_index] |= is_srgb ? 2u : 1u;
            };

            for (const auto& src_mat : ctx.materials) {
                ModelGLB::MaterialDesc md {
                    .alpha_mode = static_cast<uint32_t>(src_mat.alpha_mode),
                    .base_color_factor = { src_mat.base_color_factor[0], src_mat.base_color_factor[1], src_mat.base_color_factor[2], src_mat.base_color_factor[3] },
                    .emissive_factor = { src_mat.emissive_factor[0], src_mat.emissive_factor[1], src_mat.emissive_factor[2], src_mat.emissive_strength },
                    .metallic_factor = src_mat.metallic_factor,
                    .roughness_factor = src_mat.roughness_factor,
                    .normal_scale = src_mat.normal_scale,
                    .occlusion_strength = src_mat.occlusion_strength,
                    .alpha_cutoff = src_mat.alpha_cutoff,
                    .double_sided = src_mat.double_sided ? 1u : 0u
                };
                resolve_tex(src_mat.base_color_texture, true, md.base_color_texture_index, md.base_color_texture_sampler_index, md.base_color_texcoord_index);
                resolve_tex(src_mat.metallic_roughness_texture, false, md.metallic_roughness_texture_index, md.metallic_roughness_texture_sampler_index, md.metallic_roughness_texcoord_index);
                resolve_tex(src_mat.normal_texture, false, md.normal_texture_index, md.normal_texture_sampler_index, md.normal_texcoord_index);
                resolve_tex(src_mat.occlusion_texture, false, md.occlusion_texture_index, md.occlusion_texture_sampler_index, md.occlusion_texcoord_index);
                resolve_tex(src_mat.emissive_texture, true, md.emissive_texture_index, md.emissive_texture_sampler_index, md.emissive_texcoord_index);
                material_descs.push_back(md);
                material_names.push_back(src_mat.name);
            }

            ByteBuffer material_desc_buffer = AllocateSizedBuffer(material_descs.size() * sizeof(ModelGLB::MaterialDesc));
            if (!material_descs.empty()) {
                std::memcpy(material_desc_buffer.Data(), material_descs.data(), material_descs.size() * sizeof(ModelGLB::MaterialDesc));
            }

            std::vector<Image> images;
            images.reserve(ctx.images.size());
            for (size_t i = 0; i < ctx.images.size(); ++i) {
                const auto& src_img = ctx.images[i];
                if (src_img.buffer_view_index < 0 || static_cast<size_t>(src_img.buffer_view_index) >= ctx.buffer_views.size())
                    LFATAL("GLB image {} has invalid bufferView {} in model '{}'", i, src_img.buffer_view_index, path);
                const auto& bv = ctx.buffer_views[src_img.buffer_view_index];
                const uint64_t offset = static_cast<uint64_t>(bv.buffer_offset);
                const uint64_t length = static_cast<uint64_t>(bv.buffer_length);
                if (offset + length > bin_len)
                    LFATAL("GLB image {} bufferView out of binary chunk bounds in model '{}'", i, path);
                if (image_usage[i] == 3u)
                    LWARN("GLB image {} is referenced by both sRGB and linear material slots in model '{}'", i, path);
                const auto fmt = (image_usage[i] & 2u) ? UniDataFormat::R8G8B8A8_UNORM_SRGB : UniDataFormat::R8G8B8A8_UNORM;
                const uint8_t* img_ptr = bin_data + offset;
                if (src_img.mime_type == ModelGLBContext::Texture2DMimeType::JPEG) {
                    images.push_back(image_loader_.LoadJPEGFromMemory(img_ptr, length, fmt));
                } else {
                    images.push_back(image_loader_.LoadPNGFromMemory(img_ptr, length, fmt));
                }
            }

            std::vector<ModelGLB::Instance> instances;
            if (!ctx.scenes.empty()) {
                const size_t scene_idx = (ctx.default_scene >= 0 && static_cast<size_t>(ctx.default_scene) < ctx.scenes.size())
                    ? static_cast<size_t>(ctx.default_scene) : 0;
                for (uint64_t root : ctx.scenes[scene_idx].nodes) TraverseNode(ctx, root, IdentityMat4(), instances);
            } else {
                for (uint32_t i = 0; i < meshes.size(); ++i) {
                    instances.push_back({
                        .name = meshes[i].name,
                        .mesh_index = i,
                        .world_matrix = IdentityMat4()
                    });
                }
            }

            ByteBuffer transform_buffer = AllocateSizedBuffer(instances.size() * sizeof(std::array<float, 16>));
            for (size_t i = 0; i < instances.size(); ++i) {
                std::memcpy(transform_buffer.Data() + i * sizeof(std::array<float, 16>), instances[i].world_matrix.data(), sizeof(std::array<float, 16>));
            }

            return ModelGLB {
                .name = std::filesystem::path(path).stem().string(),
                .vertex_buffer = std::move(vertex_buffer),
                .index_buffer = std::move(index_buffer),
                .primitive_desc_buffer = std::move(primitive_desc_buffer),
                .material_desc_buffer = std::move(material_desc_buffer),
                .transform_buffer = std::move(transform_buffer),
                .primitive_descs = std::move(primitive_descs),
                .primitives = std::move(primitives),
                .material_descs = std::move(material_descs),
                .material_names = std::move(material_names),
                .images = std::move(images),
                .samplers = std::move(ctx.samplers),
                .meshes = std::move(meshes),
                .instances = std::move(instances)
            };
        }
    };
}
