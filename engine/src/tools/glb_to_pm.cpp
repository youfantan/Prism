#include "../../include/utils.h"
#include "../../include/io/ram_alloc.h"
#include "../../include/io/buffer.h"
#include "../../include/io/model.h"
#include "../../include/io/image.h"
#include "../../thirdparty/json.hpp"

using namespace Prism;
using nlohmann::json;

struct GLBHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t length;
};

struct ChunkHeader {
    uint32_t length;
    uint32_t magic;
};

struct GLBAccessor {
    enum class ComponentType {
        BYTE = 5120,
        UNSIGNED_BYTE,
        SHORT,
        UNSIGNED_SHORT,
        RESERVED,
        UNSIGNED_INT = 5125,
        FLOAT,
        COMPONENT_TYPE_SIZE
    };


    static uint32_t ParseAccessType(const std::string& type) {
        if (type == "VEC4") return 4;
        if (type == "VEC3") return 3;
        if (type == "MAT3") return 9;
        if (type == "MAT4") return 16;
        if (type == "VEC2") return 2;
        if (type == "MAT2") return 4;
        if (type == "SCALAR") return 1;
        LFATAL("Unknown accessor element type {}", type);
        return 0;
    }

    static uint32_t ParseComponentType(GLBAccessor::ComponentType component_type) {
        switch (component_type) {
            case GLBAccessor::ComponentType::FLOAT:
            case GLBAccessor::ComponentType::UNSIGNED_INT: return 4;
            case GLBAccessor::ComponentType::SHORT:
            case GLBAccessor::ComponentType::UNSIGNED_SHORT: return 2;
            case GLBAccessor::ComponentType::BYTE:
            case GLBAccessor::ComponentType::UNSIGNED_BYTE: return 1;
            default: LFATAL("Unknown accessor component type {}", static_cast<uint32_t>(component_type));
        }
        return 0;
    }

    static std::string ParseComponentTypeToString(GLBAccessor::ComponentType component_type) {
        switch (component_type) {
            case GLBAccessor::ComponentType::FLOAT: return "FLOAT / 4";
            case GLBAccessor::ComponentType::UNSIGNED_INT: return "UINT32 / 4";
            case GLBAccessor::ComponentType::SHORT: return "INT16 / 2";
            case GLBAccessor::ComponentType::UNSIGNED_SHORT: return "UINT16 / 2";
            case GLBAccessor::ComponentType::BYTE: return "INT8 / 1";
            case GLBAccessor::ComponentType::UNSIGNED_BYTE: return "UINT8 / 1";
            default: LFATAL("Unknown accessor component type {}", static_cast<uint32_t>(component_type));
        }
        return "UNKNOWN / UNKNOWN";
    }

    FixedByteBuffer buffer;
    bool normalized;
    uint32_t count;
    ComponentType component;
    std::string type;
};

struct GLBBufferView {
    uint32_t index;
    uint32_t offset;
    uint32_t length;
    uint32_t stride;
    int target;
};

struct GLBImage {
    enum class MimeType {
        JPEG,
        PNG,
        ILLEGAL_TYPE
    };

    enum Usage : uint8_t {
        USAGE_NONE = 0,
        USAGE_BASE_COLOR = 1 << 0,
        USAGE_EMISSIVE = 1 << 1,
        USAGE_METALLIC_ROUGHNESS = 1 << 2,
        USAGE_NORMAL = 1 << 3,
        USAGE_OCCLUSION = 1 << 4,
        USAGE_SRGB_MASK = USAGE_BASE_COLOR | USAGE_EMISSIVE,
        USAGE_LINEAR_MASK = USAGE_METALLIC_ROUGHNESS | USAGE_NORMAL | USAGE_OCCLUSION,
    };

    static MimeType ParseMimeType(const std::string& mime) {
        if (mime == "image/jpeg") return MimeType::JPEG;
        if (mime == "image/png") return MimeType::PNG;
        LFATAL("Unsupported Image MimeType {}", mime);
        return MimeType::ILLEGAL_TYPE;
    }

    FixedByteBuffer raw_buffer;
    MimeType type { MimeType::ILLEGAL_TYPE };
    uint8_t usage { USAGE_NONE };
};

struct GLBTexture {
    static PrismModelSerialize::PrismModelSamplerDesc::Filter ParseFilter(uint32_t filter) {
        switch (filter) {
            case 9728: return PrismModelSerialize::PrismModelSamplerDesc::Filter::NEAREST;
            case 9729: return PrismModelSerialize::PrismModelSamplerDesc::Filter::LINEAR;
            case 9984: return PrismModelSerialize::PrismModelSamplerDesc::Filter::NEAREST_MIPMAP_NEAREST;
            case 9985: return PrismModelSerialize::PrismModelSamplerDesc::Filter::LINEAR_MIPMAP_NEAREST;
            case 9986: return PrismModelSerialize::PrismModelSamplerDesc::Filter::NEAREST_MIPMAP_LINEAR;
            case 9987: return PrismModelSerialize::PrismModelSamplerDesc::Filter::LINEAR_MIPMAP_LINEAR;
            default: LFATAL("Unrecognized Sampler Filter: {}", filter);
        }
        return PrismModelSerialize::PrismModelSamplerDesc::Filter::FILTER_SIZE;
    }

    static PrismModelSerialize::PrismModelSamplerDesc::Wrap ParseWrap(uint32_t wrap) {
        switch (wrap) {
            case 33071: return PrismModelSerialize::PrismModelSamplerDesc::Wrap::CLAMP_TO_EDGE;
            case 33648: return PrismModelSerialize::PrismModelSamplerDesc::Wrap::MIRRORED_REPEAT;
            case 10497: return PrismModelSerialize::PrismModelSamplerDesc::Wrap::REPEAT;
            default: LFATAL("Unrecognized Sampler Wrap: {}", wrap);
        }
        return PrismModelSerialize::PrismModelSamplerDesc::Wrap::WRAP_SIZE;
    }

    uint32_t image { kInvalidU32 };
    uint32_t sampler { 0 };
};

Mat4DFP32 BuildGLBMatrix(const Vec3DFP32& t, const Vec4DFP32& r, const Vec3DFP32& s) {
    XMMATRIX S = XMMatrixScalingFromVector(XMLoadFloat3(reinterpret_cast<const XMFLOAT3 *>(&s)));
    XMMATRIX R = XMMatrixRotationQuaternion(XMLoadFloat4(reinterpret_cast<const XMFLOAT4 *>(&r)));
    XMMATRIX T = XMMatrixTranslationFromVector(XMLoadFloat3(reinterpret_cast<const XMFLOAT3 *>(&t)));
    Mat4DFP32 result;
    XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4 *>(&result), S * R * T);
    return result;
}

struct GLBMesh {
    struct GLBPrimitive {
        enum class Topology {
            POINTS = 0,
            LINES,
            LINE_LOOP,
            LINE_STRIP,
            TRIANGLES,
            TRIANGLE_STRIP,
            TRIANGLE_FAN,
            TOPOLOGY_SIZE
        };

        Topology topology { Topology::TRIANGLES };
        uint32_t material { kInvalidU32 };
        lazy<FixedByteBuffer> position;
        lazy<FixedByteBuffer> normal;
        lazy<FixedByteBuffer> tangent;
        lazy<FixedByteBuffer> uv0;
        lazy<FixedByteBuffer> uv1;
        lazy<FixedByteBuffer> color0;
        lazy<FixedByteBuffer> index;
        lazy<FixedByteBuffer> color1;
        lazy<FixedByteBuffer> uv2;
        lazy<FixedByteBuffer> uv3;
        PrimitiveDesc desc {};
        uint32_t indices_offset {};
        uint32_t indices_count {};
        Vec3DFP32 aabb_center {};
        Vec3DFP32 aabb_extents {};
    };

    std::vector<GLBPrimitive> primitives;
};

struct GLBNode {
    Mat4DFP32 trs {};
    std::vector<uint64_t> children {};
    GLBMesh* mesh { nullptr };
    uint32_t light { kInvalidU32 };
};

struct GLBInstance {
    struct Mesh {
        Mat4DFP32 trs;
        GLBMesh* mesh;
    };
    std::vector<Mesh> meshes;
    std::string name;
};

struct GLBContext {
    std::string path;
    std::string export_name;
    BufferAllocator& allocator;
    ByteBufferArrayView<const uint8_t> bin_view;
    std::vector<GLBBufferView> buffer_views;
    std::vector<GLBAccessor> accessors;
    std::vector<GLBNode> nodes;
    std::vector<GLBInstance> instances;
    std::vector<GLBMesh> meshes;
    std::vector<GLBImage> images;
    std::vector<GLBTexture> textures;
    std::vector<PrismModelSerialize::PrismModelSamplerDesc> sampler_descs;
    std::vector<MaterialDesc> material_descs;
    std::vector<PrismModelSerialize::PrismModelLightDesc> lights;
    std::vector<PrismModelSerialize::PrismModelLightDesc> light_descs;
};

std::string ParseName(const json& obj, const std::string& name_key) {
    if (obj.contains(name_key)) {
        RUNTIME_ASSERT(obj[name_key].is_string());
        return obj[name_key];
    }
    return "[ANONYMOUS]";
}

void ParseNodes(const json& nodes, GLBContext& context);
void ParseScenes(const json& scenes, GLBContext& context);
void ParseBufferViews(const json& root, GLBContext& context);
void ParseAccessors(const json& accessors, GLBContext& context);
void ParseTextures(const json& root, GLBContext& context);
void ParseMeshes(const json& meshes, GLBContext& context);
void ParseMaterials(const json& materials, GLBContext& context);
void ParseExtensions(const json& extensions, GLBContext& context);
void BuildPM(GLBContext& context, const std::string& output_path);

int main(int argc, char** argv) {
    microtrace::common_output_trait_with_console_and_file::configure(-1, _fileno(stdout));
    ParametersResolver param_resolver(argc, argv);
    const char* input_path;
    const char* output_path;
    std::string model_name;
    param_resolver.BindResolveTarget(input_path, "--input", true, "Usage: --input /path/to/input/file.glb");
    param_resolver.BindResolveTarget(output_path, "--output", true, "Usage: --output /path/to/output/file.pm");
    param_resolver.BindResolveTarget(model_name, "--export-name", true, "Usage: --export-name model_name (max 31 bytes)");
    param_resolver.Resolve();
    RUNTIME_ASSERT(model_name.size() <= 31);
    std::ifstream input(input_path, std::ios::in | std::ios::binary);
    std::ofstream output(output_path, std::ios::out | std::ios::binary);
    RUNTIME_ASSERT(input.good());
    RUNTIME_ASSERT(output.good());
    TLSFRAMAllocator<HeapAllocator> tlsf_allocator(TLSFAllocatorProfile{ .Total = 2048ull * 1024 * 1024, .Alignment = 16, .SecondLevelLog2 = 5 });
    BufferAllocatorAdapter allocator(tlsf_allocator);
    auto opbuffer = ReadFileIntoBuffer(allocator, input_path);
    RUNTIME_ASSERT(opbuffer.has_value());
    FixedByteBuffer& buffer = opbuffer.value();
    ByteBufferInputStream buffer_istream(buffer, 0, input_path);
    GLBHeader header;
    if (!buffer_istream.TryFetch(header) || header.magic != 0x46546C67 || header.version != 0x02 || header.length > buffer.GetReadLimit()) {
        LFATAL("Cannot parse GLB model {}: file is illegal", input_path);
    }
    ChunkHeader json_header;
    if (!buffer_istream.TryFetch(json_header) || json_header.magic != 0x4E4F534A || json_header.length > header.length - buffer_istream.ReadPosition()) {
        LFATAL("Cannot parse GLB model {}: first chunk must be json chunk", input_path);
    }
    std::string_view json_view(reinterpret_cast<const char*>(buffer_istream.CurrentData()), json_header.length);
    buffer_istream.Skip(json_header.length);
    uint64_t bin_offset = buffer_istream.ReadPosition();
    uint64_t bin_length = 0;
    if (buffer_istream.ReadPosition() < header.length) {
        ChunkHeader bin_header;
        if (!buffer_istream.TryFetch(bin_header) || bin_header.magic != 0x004E4942 || bin_header.length > header.length - buffer_istream.ReadPosition()) {
            LFATAL("Cannot parse GLB model {}: second chunk must be bin chunk", input_path);
        }
        bin_offset = buffer_istream.ReadPosition();
        bin_length = bin_header.length;
    }
    GLBContext context { .path = input_path, .export_name = model_name, .allocator = allocator, .bin_view = ByteBufferArrayView<const uint8_t> { buffer, bin_offset, bin_length } };
    const json json = json::parse(json_view);
    RUNTIME_ASSERT(json.is_object());
    ParseBufferViews(json, context);
    if (json.contains("accessors")) {
        RUNTIME_ASSERT(json["accessors"].is_array());
        ParseAccessors(json["accessors"], context);
    }
    ParseTextures(json, context);
    if (json.contains("materials")) {
        RUNTIME_ASSERT(json["materials"].is_array());
        ParseMaterials(json["materials"], context);
    }
    if (json.contains("meshes")) {
        RUNTIME_ASSERT(json["meshes"].is_array());
        ParseMeshes(json["meshes"], context);
    }
    if (json.contains("extensions")) {
        RUNTIME_ASSERT(json["extensions"].is_object());
        ParseExtensions(json["extensions"], context);
    }
    if (json.contains("nodes")) {
        RUNTIME_ASSERT(json["nodes"].is_array());
        ParseNodes(json["nodes"], context);
    }
    if (json.contains("scenes")) {
        RUNTIME_ASSERT(json["scenes"].is_array());
        ParseScenes(json["scenes"], context);
    }
    BuildPM(context, output_path);
}

std::tuple<FixedByteBuffer, std::vector<PrismModelSerialize::PrismModelImageDesc>> BuildPMImages(GLBContext& context, PrismModelSerialize::PrismModelDesc& desc) {
    lazy<FixedByteBuffer> image_buffer;
    std::vector<PrismModelSerialize::PrismModelImageDesc> image_descs;
    {
        std::vector<FixedByteBuffer> image_buffers;
        uint32_t image_offset {};
        auto save_encoded = [&](EncodedPixels&& pixels_rref) {
            auto pixels = std::move(pixels_rref);
            PrismModelSerialize::PrismModelImageDesc desc {
                .format = pixels.format,
                .mip_count = pixels.mip_count,
                .width = pixels.width,
                .height = pixels.height,
                .length = static_cast<uint32_t>(pixels.pixels.GetWriteLimit()),
                .offset = image_offset
            };
            image_descs.push_back(desc);
            image_offset += static_cast<uint32_t>(pixels.pixels.GetReadLimit());
            image_buffers.emplace_back(std::move(pixels.pixels));
        };
        for (uint64_t i = 0; i < context.images.size(); ++i) {
            auto& img = context.images[i];
            const bool has_srgb = (img.usage & GLBImage::USAGE_SRGB_MASK) != 0;
            const bool has_linear = (img.usage & GLBImage::USAGE_LINEAR_MASK) != 0;
            if (has_srgb && has_linear) {
                LFATAL("Image #{} in model {} is shared between sRGB and linear material slots (usage=0x{:02X})", i, context.path, img.usage);
            }
            const GammaCurve gamma = has_linear ? GammaCurve::LINEAR : GammaCurve::sRGB;
            if (img.type != GLBImage::MimeType::JPEG && img.type != GLBImage::MimeType::PNG) {
                LFATAL("Unsupported image mime type {}", static_cast<uint32_t>(img.type));
            }
            LDEBUG("Processing image {} / {}", i, context.images.size() - 1);
            RawPixels pixels = (img.type == GLBImage::MimeType::JPEG)
                ? DecompressJPG(std::move(img.raw_buffer), gamma)
                : DecompressPNG(std::move(img.raw_buffer), gamma);
            LDEBUG("\tFinished decompressing image {}", i);
            if (img.usage == GLBImage::USAGE_OCCLUSION) {
                save_encoded(EncodeBC4(std::move(pixels)));
                LDEBUG("\tFinished encode BC4 image {}", i);
            }
            else if (img.usage == GLBImage::USAGE_NORMAL) {
                save_encoded(EncodeBC5(std::move(pixels)));
                LDEBUG("\tFinished encode BC5 image {}", i);
            }
            else {
                save_encoded(EncodeBC7(std::move(pixels)));
                LDEBUG("\tFinished encode BC7 image {}", i);
            }
        }
        image_buffer.construct(context.allocator, image_offset, 0);
        ByteBufferOutputStream image_write_view(image_buffer.get());
        for (auto& b : image_buffers) {
            image_write_view.Append(b.Data(), b.GetReadLimit());
        }
    }
    desc.image_desc_count = context.images.size();
    return { std::move(image_buffer.take()), std::move(image_descs) };
}

std::tuple<FixedByteBuffer, FixedByteBuffer, std::vector<PrismModelSerialize::PrismModelPrimitiveDesc>, std::vector<PrismModelSerialize::PrismModelInstanceDesc>> BuildPMVertexAndIndex(GLBContext& context, PrismModelSerialize::PrismModelDesc& desc) {
    lazy<FixedByteBuffer> index_buffer;
    lazy<FixedByteBuffer> vertex_buffer;
    std::vector<PrismModelSerialize::PrismModelPrimitiveDesc> primitives;
    std::vector<PrismModelSerialize::PrismModelInstanceDesc> instances;
    {
        std::vector<FixedByteBuffer> index_buffers; uint32_t index_offset {};
        std::vector<FixedByteBuffer> position_buffers; uint32_t position_offset {};
        std::vector<FixedByteBuffer> normal_buffers; uint32_t normal_offset {};
        std::vector<FixedByteBuffer> tangent_buffers; uint32_t tangent_offset {};
        std::vector<FixedByteBuffer> uv0_buffers; uint32_t uv0_offset {};
        std::vector<FixedByteBuffer> uv1_buffers; uint32_t uv1_offset {};
        std::vector<FixedByteBuffer> color0_buffers; uint32_t color0_offset {};
        std::vector<FixedByteBuffer> color1_buffers; uint32_t color1_offset {};
        std::vector<FixedByteBuffer> uv2_buffers; uint32_t uv2_offset {};
        std::vector<FixedByteBuffer> uv3_buffers; uint32_t uv3_offset {};
        auto append = [](lazy<FixedByteBuffer>& attr, std::vector<FixedByteBuffer>& buffers, uint32_t& group_offset, uint32_t& desc_offset) {
            if (!attr.available()) { desc_offset = kInvalidU32; return; }
            desc_offset = group_offset;
            group_offset += static_cast<uint32_t>(attr->GetReadLimit());
            buffers.push_back(attr.take());
        };
        for (uint64_t i = 0; i < context.meshes.size(); ++i) {
            for (uint64_t j = 0; j < context.meshes[i].primitives.size(); ++j) {
                auto& primitive = context.meshes[i].primitives[j];
                primitive.desc.vertices_count = primitive.position.get().GetReadLimit() / sizeof(Vec3DFP32);
                append(primitive.position, position_buffers, position_offset, primitive.desc.pos_offset);
                append(primitive.normal, normal_buffers, normal_offset, primitive.desc.normal_offset);
                append(primitive.tangent, tangent_buffers, tangent_offset, primitive.desc.tangent_offset);
                append(primitive.uv0, uv0_buffers, uv0_offset, primitive.desc.uv0_offset);
                append(primitive.uv1, uv1_buffers, uv1_offset, primitive.desc.uv1_offset);
                append(primitive.color0, color0_buffers, color0_offset, primitive.desc.color0_offset);
                append(primitive.color1, color1_buffers, color1_offset, primitive.desc.color1_offset);
                append(primitive.uv2, uv2_buffers, uv2_offset, primitive.desc.uv2_offset);
                append(primitive.uv3, uv3_buffers, uv3_offset, primitive.desc.uv3_offset);
                primitive.indices_count = primitive.index.get().GetReadLimit() / sizeof(uint32_t);
                primitive.desc.indices_count = primitive.indices_count;
                append(primitive.index, index_buffers, index_offset, primitive.indices_offset);
                primitive.desc.material_index = primitive.material;
            }
        }
        const uint64_t normal_base = position_offset;
        const uint64_t tangent_base = normal_base + normal_offset;
        const uint64_t uv0_base = tangent_base + tangent_offset;
        const uint64_t uv1_base = uv0_base + uv0_offset;
        const uint64_t color0_base = uv1_base + uv1_offset;
        const uint64_t color1_base = color0_base + color0_offset;
        const uint64_t uv2_base = color1_base + color1_offset;
        const uint64_t uv3_base = uv2_base + uv2_offset;
        const uint64_t total = uv3_base + uv3_offset;
        RUNTIME_ASSERT(total < kInvalidU32);
        vertex_buffer.construct(context.allocator, total, 0);
        ByteBufferOutputStream stream(vertex_buffer.get());
        for (auto* group : { &position_buffers, &normal_buffers, &tangent_buffers, &uv0_buffers, &uv1_buffers, &color0_buffers, &color1_buffers, &uv2_buffers, &uv3_buffers }) {
            for (auto& buffer : *group) stream.Append(buffer.Data(), buffer.GetReadLimit());
        }
        RUNTIME_ASSERT(index_offset < kInvalidU32);
        index_buffer.construct(context.allocator, index_offset, 0);
        ByteBufferOutputStream index_stream(index_buffer.get());
        for (auto& buffer : index_buffers) index_stream.Append(buffer.Data(), buffer.GetReadLimit());
        auto rebase = [](uint32_t& desc_offset, uint64_t base) {
            if (desc_offset != kInvalidU32) desc_offset = static_cast<uint32_t>(desc_offset + base);
        };
        for (uint64_t i = 0; i < context.meshes.size(); ++i) {
            for (uint64_t j = 0; j < context.meshes[i].primitives.size(); ++j) {
                auto& desc = context.meshes[i].primitives[j].desc;
                rebase(desc.normal_offset, normal_base);
                rebase(desc.tangent_offset, tangent_base);
                rebase(desc.uv0_offset, uv0_base);
                rebase(desc.uv1_offset, uv1_base);
                rebase(desc.color0_offset, color0_base);
                rebase(desc.color1_offset, color1_base);
                rebase(desc.uv2_offset, uv2_base);
                rebase(desc.uv3_offset, uv3_base);
            }
        }
        for (uint64_t i = 0; i < context.instances.size(); ++i) {
            uint32_t primitive_count {};
            for (uint64_t j = 0; j < context.instances[i].meshes.size(); ++j) {
                for (uint64_t k = 0; k < context.instances[i].meshes[j].mesh->primitives.size(); ++k) {
                    primitives.push_back({
                        .primitive_desc = context.instances[i].meshes[j].mesh->primitives[k].desc,
                        .indices_offset = context.instances[i].meshes[j].mesh->primitives[k].indices_offset,
                        .indices_count = context.instances[i].meshes[j].mesh->primitives[k].indices_count,
                        .transform = context.instances[i].meshes[j].trs,
                        .aabb_center = context.instances[i].meshes[j].mesh->primitives[k].aabb_center,
                        .aabb_extents = context.instances[i].meshes[j].mesh->primitives[k].aabb_extents
                    });
                    ++primitive_count;
                }
            }
            instances.emplace_back(GenerateUID(), primitive_count);
        }
    }
    desc.drawable_primitive_count = primitives.size();
    desc.drawable_instance_count = instances.size();
    return { std::move(vertex_buffer.take()), std::move(index_buffer.take()), std::move(primitives), std::move(instances) };
}

std::vector<PrismModelSerialize::PrismModelSamplerDesc> BuildPMSamplers(GLBContext& context, PrismModelSerialize::PrismModelDesc& desc) {
    desc.sampler_desc_count = context.sampler_descs.size();
    return std::move(context.sampler_descs);
}

std::vector<MaterialDesc> BuildPMMaterials(GLBContext& context, PrismModelSerialize::PrismModelDesc& desc) {
    desc.material_desc_count = context.material_descs.size();
    return std::move(context.material_descs);
}

std::vector<PrismModelSerialize::PrismModelLightDesc> BuildPMLights(GLBContext& context, PrismModelSerialize::PrismModelDesc& desc) {
    desc.light_desc_count = context.light_descs.size();
    return std::move(context.light_descs);
}

void BuildPM(GLBContext& context, const std::string& output_path) {
    LDEBUG("Begin to build Prism Model '{}'", output_path);
    PrismModelSerialize::PrismModelDesc desc {};
    desc.version = 1;
    memcpy(desc.name, &context.export_name[0], context.export_name.size());
    auto [vertex_buffer, index_buffer, primitives, instances] = BuildPMVertexAndIndex(context, desc);
    auto [image_buffer, image_desc] = BuildPMImages(context, desc);
    auto samplers = BuildPMSamplers(context, desc);
    auto materials = BuildPMMaterials(context, desc);
    auto lights = BuildPMLights(context, desc);
    FlexibleByteBuffer model_buffer(context.allocator, 32 * 1024 * 1024);
    ByteBufferOutputStream model_view(model_buffer, 0, output_path);
    model_view.Append(desc);
    for (auto& image : image_desc) model_view.Append(image);
    for (auto& sampler : samplers) model_view.Append(sampler);
    for (auto& material : materials) model_view.Append(material);
    for (auto& light : lights) model_view.Append(light);
    for (auto& primitive : primitives) model_view.Append(primitive);
    for (auto& instance : instances) model_view.Append(instance);
    LDEBUG("Finished Prism Model Description building");
    auto aggregation = [](FixedByteBuffer&& src, ByteBufferOutputStream& dst) -> std::tuple<uint32_t, uint32_t> {
        auto moved = std::move(src);
        auto off = static_cast<uint32_t>(dst.WritePosition());
        auto len = static_cast<uint32_t>(moved.GetReadLimit());
        dst.Append(moved.Data(), moved.GetReadLimit());
        return { off, len };
    };
    auto [image_off, image_len] = aggregation(std::move(image_buffer), model_view);
    auto [vb_off, vb_len] = aggregation(std::move(vertex_buffer), model_view);
    auto [ib_off, ib_len] = aggregation(std::move(index_buffer), model_view);
    FixedByteBuffer frozen_model = std::move(model_buffer).Freeze();
    ByteBufferStructuredView<PrismModelSerialize::PrismModelDesc> p_desc(frozen_model, 0);
    p_desc->image_buffer_offset = image_off;
    p_desc->image_buffer_length = image_len;
    p_desc->vertex_buffer_offset = vb_off;
    p_desc->vertex_buffer_length = vb_len;
    p_desc->index_buffer_offset = ib_off;
    p_desc->index_buffer_length = ib_len;
    WriteBufferIntoFile(frozen_model, output_path);
}

void ParseBufferViews(const json& root, GLBContext& context) {
    if (!root.contains("buffers")) return;
    const auto& buffers = root["buffers"];
    RUNTIME_ASSERT(buffers.is_array() && buffers.size() == 1);
    if (!root.contains("bufferViews")) return;
    RUNTIME_ASSERT(root["bufferViews"].is_array());
    const auto& buffer_views = root["bufferViews"];
    context.buffer_views.resize(buffer_views.size());
    for (uint64_t i = 0; i < buffer_views.size(); ++i) {
        const auto& buffer_view = buffer_views[i];
        RUNTIME_ASSERT(buffer_view.is_object());
        RUNTIME_ASSERT(buffer_view.contains("buffer") && buffer_view["buffer"].is_number_unsigned() && buffer_view["buffer"].get<uint64_t>() == 0);
        RUNTIME_ASSERT(buffer_view.contains("byteLength") && buffer_view["byteLength"].is_number_unsigned() && buffer_view["byteLength"].get<uint64_t>() > 0);
        context.buffer_views[i].index = buffer_view["buffer"];
        context.buffer_views[i].length = buffer_view["byteLength"];
        if (buffer_view.contains("byteStride")) {
            RUNTIME_ASSERT(buffer_view["byteStride"].is_number_unsigned());
            const uint32_t stride = buffer_view["byteStride"];
            RUNTIME_ASSERT(stride >= 4 && stride <= 252);
            context.buffer_views[i].stride = stride;
        } else context.buffer_views[i].stride = 0;
        if (buffer_view.contains("byteOffset")) {
            RUNTIME_ASSERT(buffer_view["byteOffset"].is_number_unsigned());
            context.buffer_views[i].offset = buffer_view["byteOffset"];
        } else context.buffer_views[i].offset = 0;
        if (buffer_view.contains("target")) {
            RUNTIME_ASSERT(buffer_view["target"].is_number_integer());
            context.buffer_views[i].target = buffer_view["target"];
        } else context.buffer_views[i].target = 0;
        const uint64_t offset = context.buffer_views[i].offset;
        const uint64_t length = context.buffer_views[i].length;
        RUNTIME_ASSERT(offset <= context.bin_view.GetLength() && length <= context.bin_view.GetLength() - offset);
    }
}

void ParseAccessors(const json& accessors, GLBContext& context) {
    context.accessors.reserve(accessors.size());
    for (uint64_t i = 0; i < accessors.size(); ++i) {
        const auto& accessor = accessors[i];
        RUNTIME_ASSERT(accessor.is_object());
        RUNTIME_ASSERT(accessor.contains("count") && accessor["count"].is_number_unsigned() && accessor["count"].get<uint64_t>() > 0);
        RUNTIME_ASSERT(accessor.contains("componentType") && accessor["componentType"].is_number_unsigned());
        RUNTIME_ASSERT(accessor.contains("type") && accessor["type"].is_string());
        const auto comp_type = static_cast<GLBAccessor::ComponentType>(accessor["componentType"].get<uint32_t>());
        const uint64_t comp_size = GLBAccessor::ParseComponentType(comp_type);
        const uint64_t type_size = GLBAccessor::ParseAccessType(accessor["type"]);
        const uint64_t elem_size = comp_size * type_size;
        const uint32_t count = accessor["count"];
        uint64_t byte_offset {};
        if (accessor.contains("byteOffset")) {
            RUNTIME_ASSERT(accessor["byteOffset"].is_number_unsigned());
            byte_offset = accessor["byteOffset"];
        }
        FixedByteBuffer buffer(context.allocator, static_cast<uint64_t>(count) * elem_size);
        buffer.Zero();
        ByteBufferArrayView<uint8_t> view(buffer);
        if (accessor.contains("bufferView")) {
            RUNTIME_ASSERT(accessor["bufferView"].is_number_unsigned() && accessor["bufferView"].get<uint64_t>() < context.buffer_views.size());
            const auto& buffer_view = context.buffer_views[accessor["bufferView"].get<uint64_t>()];
            const uint64_t stride = buffer_view.stride == 0 ? elem_size : buffer_view.stride;
            RUNTIME_ASSERT(stride >= elem_size && byte_offset <= buffer_view.length);
            const uint64_t required = (static_cast<uint64_t>(count) - 1) * stride + elem_size;
            RUNTIME_ASSERT(required <= buffer_view.length - byte_offset);
            if (stride == elem_size) {
                memcpy(&view[0], &context.bin_view[buffer_view.offset + byte_offset], static_cast<uint64_t>(count) * elem_size);
            } else {
                for (uint64_t e = 0; e < count; ++e) {
                    memcpy(&view[e * elem_size], &context.bin_view[buffer_view.offset + byte_offset + e * stride], elem_size);
                }
            }
        }
        if (accessor.contains("sparse")) {
            const auto& sparse = accessor["sparse"];
            RUNTIME_ASSERT(sparse.is_object());
            RUNTIME_ASSERT(sparse.contains("count") && sparse["count"].is_number_unsigned());
            const uint32_t sparse_count = sparse["count"];
            RUNTIME_ASSERT(sparse_count <= count);
            RUNTIME_ASSERT(sparse.contains("indices") && sparse["indices"].is_object());
            RUNTIME_ASSERT(sparse.contains("values") && sparse["values"].is_object());
            const auto& indices = sparse["indices"];
            const auto& values = sparse["values"];
            RUNTIME_ASSERT(indices.contains("bufferView") && indices["bufferView"].is_number_unsigned() && indices["bufferView"].get<uint64_t>() < context.buffer_views.size());
            RUNTIME_ASSERT(indices.contains("componentType") && indices["componentType"].is_number_unsigned());
            RUNTIME_ASSERT(!indices.contains("byteOffset") || indices["byteOffset"].is_number_unsigned());
            const auto i_comp = static_cast<GLBAccessor::ComponentType>(indices["componentType"].get<uint32_t>());
            RUNTIME_ASSERT(i_comp == GLBAccessor::ComponentType::UNSIGNED_BYTE || i_comp == GLBAccessor::ComponentType::UNSIGNED_SHORT || i_comp == GLBAccessor::ComponentType::UNSIGNED_INT);
            const uint64_t i_buffer_view = indices["bufferView"];
            const uint64_t i_offset = indices.contains("byteOffset") ? indices["byteOffset"].get<uint64_t>() : 0;
            const uint64_t i_stride = GLBAccessor::ParseComponentType(i_comp);
            RUNTIME_ASSERT(values.contains("bufferView") && values["bufferView"].is_number_unsigned() && values["bufferView"].get<uint64_t>() < context.buffer_views.size());
            RUNTIME_ASSERT(!values.contains("byteOffset") || values["byteOffset"].is_number_unsigned());
            const uint64_t v_buffer_view = values["bufferView"];
            const uint64_t v_offset = values.contains("byteOffset") ? values["byteOffset"].get<uint64_t>() : 0;
            const auto& i_view = context.buffer_views[i_buffer_view];
            const auto& v_view = context.buffer_views[v_buffer_view];
            RUNTIME_ASSERT(i_view.stride == 0 && i_offset <= i_view.length && static_cast<uint64_t>(sparse_count) * i_stride <= i_view.length - i_offset);
            const uint64_t v_stride = v_view.stride == 0 ? elem_size : v_view.stride;
            RUNTIME_ASSERT(v_stride >= elem_size && v_offset <= v_view.length);
            if (sparse_count > 0) {
                const uint64_t v_required = (static_cast<uint64_t>(sparse_count) - 1) * v_stride + elem_size;
                RUNTIME_ASSERT(v_required <= v_view.length - v_offset);
            }
            for (uint64_t j = 0; j < sparse_count; ++j) {
                uint32_t index {};
                memcpy(&index, &context.bin_view[i_view.offset + i_offset + j * i_stride], i_stride);
                RUNTIME_ASSERT(index < count);
                memcpy(&view[static_cast<uint64_t>(index) * elem_size], &context.bin_view[v_view.offset + v_offset + j * v_stride], elem_size);
            }
        }
        bool normalized = false;
        if (accessor.contains("normalized")) {
            RUNTIME_ASSERT(accessor["normalized"].is_boolean());
            normalized = accessor["normalized"].get<bool>();
        }
        context.accessors.emplace_back(std::move(buffer), normalized, count, comp_type, accessor["type"]);
    }
}

void ParseNodes(const json& nodes, GLBContext& context) {
    context.nodes.resize(nodes.size());
    for (uint64_t i = 0; i < nodes.size(); ++i) {
        const auto& node = nodes[i];
        RUNTIME_ASSERT(node.is_object());
        LDEBUG("Parsing node '{}' of model {}", ParseName(node, "name"), context.path);
        if (node.contains("mesh")) {
            RUNTIME_ASSERT(node["mesh"].is_number_unsigned() && node["mesh"].get<uint64_t>() < context.meshes.size());
            context.nodes[i].mesh = &context.meshes[node["mesh"].get<uint64_t>()];
        }
        if (node.contains("extensions") && node["extensions"].is_object() && node["extensions"].contains("KHR_lights_punctual")) {
            const auto& ext = node["extensions"]["KHR_lights_punctual"];
            RUNTIME_ASSERT(ext.is_object() && ext.contains("light") && ext["light"].is_number_unsigned());
            const uint64_t light_idx = ext["light"].get<uint64_t>();
            RUNTIME_ASSERT(light_idx < context.lights.size());
            context.nodes[i].light = static_cast<uint32_t>(light_idx);
        }
        if (node.contains("children")) {
            const auto& children = node["children"];
            RUNTIME_ASSERT(children.is_array());
            context.nodes[i].children.resize(children.size());
            for (uint64_t j = 0; j < children.size(); ++j) {
                RUNTIME_ASSERT(children[j].is_number_unsigned() && children[j].get<uint64_t>() < nodes.size());
                context.nodes[i].children[j] = children[j];
            }
        }
        if (node.contains("matrix")) {
            const auto& matrix = node["matrix"];
            RUNTIME_ASSERT(matrix.is_array() && matrix.size() == 16);
            for (uint64_t j = 0; j < 16; ++j) {
                RUNTIME_ASSERT(matrix[j].is_number());
                context.nodes[i].trs[j] = matrix[j].get<float>();
            }
        } else {
            Vec3DFP32 t { 0.0f, 0.0f, 0.0f };
            Vec4DFP32 r { 0.0f, 0.0f, 0.0f, 1.0f };
            Vec3DFP32 s { 1.0f, 1.0f, 1.0f };
            if (node.contains("translation")) {
                const auto& translation = node["translation"];
                RUNTIME_ASSERT(translation.is_array() && translation.size() == 3);
                for (uint64_t j = 0; j < 3; ++j) {
                    RUNTIME_ASSERT(translation[j].is_number());
                    t[j] = translation[j].get<float>();
                }
            }
            if (node.contains("rotation")) {
                const auto& rotation = node["rotation"];
                RUNTIME_ASSERT(rotation.is_array() && rotation.size() == 4);
                for (uint64_t j = 0; j < 4; ++j) {
                    RUNTIME_ASSERT(rotation[j].is_number());
                    r[j] = rotation[j].get<float>();
                }
            }
            if (node.contains("scale")) {
                const auto& scale = node["scale"];
                RUNTIME_ASSERT(scale.is_array() && scale.size() == 3);
                for (uint64_t j = 0; j < 3; ++j) {
                    RUNTIME_ASSERT(scale[j].is_number());
                    s[j] = scale[j].get<float>();
                }
            }
            context.nodes[i].trs = BuildGLBMatrix(t, r, s);
        }
    }
}

void ParseScenes(const json& scenes, GLBContext& context) {
    auto mul_mat = [](const Mat4DFP32& local, const Mat4DFP32& parent) {
        XMMATRIX mat_local = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4 *>(&local));
        XMMATRIX mat_parent = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4 *>(&parent));
        Mat4DFP32 result;
        XMStoreFloat4x4(reinterpret_cast<XMFLOAT4X4 *>(&result), mat_local * mat_parent);
        return result;
    };
    struct StackFrame {
        uint64_t node_index;
        Mat4DFP32 world_trs;
    };
    context.instances.resize(scenes.size());
    std::vector<uint8_t> visited;
    std::vector<StackFrame> stack;
    for (uint64_t i = 0; i < scenes.size(); ++i) {
        auto& instance = context.instances[i];
        const auto& scene = scenes[i];
        RUNTIME_ASSERT(scene.is_object());
        LDEBUG("Parsing scene '{}' of model {}", ParseName(scene, "name"), context.path);
        if (scene.contains("nodes")) {
            const auto& root_nodes = scene["nodes"];
            RUNTIME_ASSERT(root_nodes.is_array());
            visited.assign(context.nodes.size(), 0);
            for (uint64_t n = 0; n < root_nodes.size(); ++n) {
                RUNTIME_ASSERT(root_nodes[n].is_number_unsigned() && root_nodes[n].get<uint64_t>() < context.nodes.size());
                const uint64_t root_idx = root_nodes[n].get<uint64_t>();
                RUNTIME_ASSERT(!visited[root_idx]);
                visited[root_idx] = 1;
                stack.push_back(StackFrame {
                    .node_index = root_idx,
                    .world_trs = context.nodes[root_idx].trs
                });
            }
            while (!stack.empty()) {
                const StackFrame current = stack.back();
                stack.pop_back();
                const auto& node = context.nodes[current.node_index];
                if (node.mesh != nullptr) {
                    instance.meshes.push_back(GLBInstance::Mesh {
                        .trs = current.world_trs,
                        .mesh = node.mesh
                    });
                }
                if (node.light != kInvalidU32) {
                    using LightType = PrismModelSerialize::PrismModelLightDesc::Type;
                    PrismModelSerialize::PrismModelLightDesc light = context.lights[node.light];
                    light.uid = GenerateUID();
                    XMMATRIX M = XMLoadFloat4x4(reinterpret_cast<const XMFLOAT4X4*>(&current.world_trs));
                    XMVECTOR pos = XMVector3TransformCoord(XMVectorZero(), M);
                    XMVECTOR dir = XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(0.0f, 0.0f, -1.0f, 0.0f), M));
                    if (light.type == LightType::DIRECTIONAL_CAST) {
                        XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(light.direction), dir);
                    } else if (light.type == LightType::POINT_CAST) {
                        XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(light.position), pos);
                    } else if (light.type == LightType::SPOT_CAST) {
                        XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(light.position), pos);
                        XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(light.direction), dir);
                    }
                    context.light_descs.push_back(light);
                }
                for (uint64_t c = 0; c < node.children.size(); ++c) {
                    const uint64_t child_idx = node.children[c];
                    RUNTIME_ASSERT(child_idx < context.nodes.size() && !visited[child_idx]);
                    visited[child_idx] = 1;
                    stack.push_back(StackFrame {
                        .node_index = child_idx,
                        .world_trs = mul_mat(context.nodes[child_idx].trs, current.world_trs)
                    });
                }
            }
        }
        LDEBUG("\tScene '{}' resolved {} mesh instances", ParseName(scene, "name"), instance.meshes.size());
    }
}

template<typename T>
FixedByteBuffer NormalizeUV(const FixedByteBuffer& origin) {
    ByteBufferArrayView<const T> acc_view(origin);
    FixedByteBuffer fpbuffer(origin.GetAllocator(), sizeof(float) * acc_view.GetLength());
    ByteBufferArrayView<float> fp_view(fpbuffer);
    for (uint64_t e = 0; e < acc_view.GetLength(); ++e) {
        fp_view[e] = static_cast<float>(acc_view[e]) / static_cast<float>(std::numeric_limits<T>::max());
    }
    if constexpr (std::is_same_v<T, uint16_t>) {
        LDEBUG("\t\tNormalized UV attribute from UINT16 to FLOAT");
    } else {
        LDEBUG("\t\tNormalized UV attribute from UINT8 to FLOAT");
    }
    return fpbuffer;
}

template<typename T>
FixedByteBuffer NormalizeColor3(const FixedByteBuffer& origin) {
    ByteBufferArrayView<const T> acc_view(origin);
    FixedByteBuffer fpbuffer(origin.GetAllocator(), sizeof(float) * 4 * (acc_view.GetLength() / 3));
    ByteBufferArrayView<float> fp_view(fpbuffer);
    constexpr float scale = std::is_floating_point_v<T> ? 1.0f : (1.0f / static_cast<float>(std::numeric_limits<T>::max()));
    for (uint64_t e = 0; e < acc_view.GetLength() / 3; ++e) {
        fp_view[e * 4 + 0] = static_cast<float>(acc_view[e * 3 + 0]) * scale;
        fp_view[e * 4 + 1] = static_cast<float>(acc_view[e * 3 + 1]) * scale;
        fp_view[e * 4 + 2] = static_cast<float>(acc_view[e * 3 + 2]) * scale;
        fp_view[e * 4 + 3] = 1.0f;
    }
    if constexpr (std::is_same_v<T, float>) {
        LDEBUG("\t\tCompleted FLOAT COLOR attribute from RGB to RGBA");
    } else if constexpr (std::is_same_v<T, uint16_t>) {
        LDEBUG("\t\tNormalized COLOR attribute from UINT16 to FLOAT / Complete RGB to RGBA");
    } else {
        LDEBUG("\t\tNormalized COLOR attribute from UINT8 to FLOAT / Complete RGB to RGBA");
    }
    return fpbuffer;
}

template<typename T>
FixedByteBuffer NormalizeColor4(const FixedByteBuffer& origin) {
    ByteBufferArrayView<const T> acc_view(origin);
    FixedByteBuffer fpbuffer(origin.GetAllocator(), sizeof(float) * acc_view.GetLength());
    ByteBufferArrayView<float> fp_view(fpbuffer);
    for (uint64_t e = 0; e < acc_view.GetLength() / 4; ++e) {
        fp_view[e * 4 + 0] = static_cast<float>(acc_view[e * 4 + 0]) / static_cast<float>(std::numeric_limits<T>::max());
        fp_view[e * 4 + 1] = static_cast<float>(acc_view[e * 4 + 1]) / static_cast<float>(std::numeric_limits<T>::max());
        fp_view[e * 4 + 2] = static_cast<float>(acc_view[e * 4 + 2]) / static_cast<float>(std::numeric_limits<T>::max());
        fp_view[e * 4 + 3] = static_cast<float>(acc_view[e * 4 + 3]) / static_cast<float>(std::numeric_limits<T>::max());
    }
    if constexpr (std::is_same_v<T, uint16_t>) {
        LDEBUG("\t\tNormalized COLOR attribute from UINT16 to FLOAT");
    } else {
        LDEBUG("\t\tNormalized COLOR attribute from UINT8 to FLOAT");
    }
    return fpbuffer;
}

void ParseMeshes(const json& meshes, GLBContext& context) {
    constexpr uint32_t kAttrPosExistsMask = 0b1;
    constexpr uint32_t kAttrNormalExistsMask = 0b10;
    constexpr uint32_t kAttrTangentExistsMask = 0b1000;
    constexpr uint32_t kAttrTexcoord0ExistsMask = 0b10000;
    constexpr uint32_t kAttrTexcoord1ExistsMask = 0b100000;
    constexpr uint32_t kAttrTexcoord2ExistsMask = 0b1000000;
    constexpr uint32_t kAttrTexcoord3ExistsMask = 0b10000000;
    constexpr uint32_t kAttrColor0ExistsMask = 0b100000000;
    constexpr uint32_t kAttrColor1ExistsMask = 0b1000000000;
    constexpr uint32_t kAttrIndexExistsMask = 0b10000000000;

    context.meshes.resize(meshes.size());
    auto place_normalized_uv = [&](GLBAccessor& accessor, lazy<FixedByteBuffer>& target) {
        RUNTIME_ASSERT(!target.available());
        RUNTIME_ASSERT(accessor.type == "VEC2");
        RUNTIME_ASSERT(accessor.component == GLBAccessor::ComponentType::FLOAT || accessor.component == GLBAccessor::ComponentType::UNSIGNED_SHORT || accessor.component == GLBAccessor::ComponentType::UNSIGNED_BYTE);
        if (accessor.component == GLBAccessor::ComponentType::FLOAT) {
            RUNTIME_ASSERT(!accessor.normalized);
            target.construct(accessor.buffer.Clone());
        } else {
            RUNTIME_ASSERT(accessor.normalized);
            if (accessor.component == GLBAccessor::ComponentType::UNSIGNED_SHORT) {
                target.construct(NormalizeUV<uint16_t>(accessor.buffer));
            } else {
                target.construct(NormalizeUV<uint8_t>(accessor.buffer));
            }
        }
    };
    auto place_normalized_color = [&](GLBAccessor& accessor, lazy<FixedByteBuffer>& target) {
        RUNTIME_ASSERT(!target.available());
        RUNTIME_ASSERT(accessor.type == "VEC3" || accessor.type == "VEC4");
        RUNTIME_ASSERT(accessor.component == GLBAccessor::ComponentType::FLOAT || accessor.component == GLBAccessor::ComponentType::UNSIGNED_SHORT || accessor.component == GLBAccessor::ComponentType::UNSIGNED_BYTE);
        if (accessor.component == GLBAccessor::ComponentType::FLOAT) {
            RUNTIME_ASSERT(!accessor.normalized);
            if (accessor.type == "VEC3") target.construct(NormalizeColor3<float>(accessor.buffer));
            else target.construct(accessor.buffer.Clone());
        } else {
            RUNTIME_ASSERT(accessor.normalized);
            if (accessor.component == GLBAccessor::ComponentType::UNSIGNED_SHORT) {
                if (accessor.type == "VEC3") target.construct(NormalizeColor3<uint16_t>(accessor.buffer));
                else target.construct(NormalizeColor4<uint16_t>(accessor.buffer));
            } else {
                if (accessor.type == "VEC3") target.construct(NormalizeColor3<uint8_t>(accessor.buffer));
                else target.construct(NormalizeColor4<uint8_t>(accessor.buffer));
            }
        }
    };
    auto generate_aabb = [](const FixedByteBuffer& positions, const FixedByteBuffer& indices) {
        ByteBufferArrayView<const Vec3DFP32> pos_arr(positions, 0, positions.GetReadLimit() / sizeof(Vec3DFP32));
        ByteBufferArrayView<const uint32_t> idx_arr(indices, 0, indices.GetReadLimit() / sizeof(uint32_t));
        Vec3DFP32 bmin { std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max() };
        Vec3DFP32 bmax { std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest() };
        for (const uint32_t idx : idx_arr) {
            const auto& p = pos_arr[idx];
            bmin.x = std::min(bmin.x, p.x); bmin.y = std::min(bmin.y, p.y); bmin.z = std::min(bmin.z, p.z);
            bmax.x = std::max(bmax.x, p.x); bmax.y = std::max(bmax.y, p.y); bmax.z = std::max(bmax.z, p.z);
        }
        return std::make_pair(
            Vec3DFP32 { (bmin.x + bmax.x) * 0.5f, (bmin.y + bmax.y) * 0.5f, (bmin.z + bmax.z) * 0.5f },
            Vec3DFP32 { (bmax.x - bmin.x) * 0.5f, (bmax.y - bmin.y) * 0.5f, (bmax.z - bmin.z) * 0.5f }
        );
    };
    for (uint64_t i = 0; i < meshes.size(); ++i) {
        RUNTIME_ASSERT(meshes[i].is_object() && meshes[i].contains("primitives") && meshes[i]["primitives"].is_array());
        LDEBUG("Parsing mesh '{}' of model {}", ParseName(meshes[i], "name"), context.path);
        const auto& primitives = meshes[i]["primitives"];
        context.meshes[i].primitives.resize(primitives.size());
        for (uint64_t p = 0; p < primitives.size(); ++p) {
            const auto& primitive = primitives[p];
            uint32_t attr_exists_info {};
            RUNTIME_ASSERT(primitive.is_object());
            LDEBUG("Parsing primitive #{} of model {}", p, context.path);
            if (primitive.contains("indices")) {
                attr_exists_info |= kAttrIndexExistsMask;
                LDEBUG("\tFound primitive indices");
                RUNTIME_ASSERT(primitive["indices"].is_number_unsigned() && primitive["indices"].get<uint64_t>() < context.accessors.size());
                auto& accessor = context.accessors[primitive["indices"].get<uint64_t>()];
                RUNTIME_ASSERT(!accessor.normalized && accessor.type == "SCALAR" && (accessor.component == GLBAccessor::ComponentType::UNSIGNED_INT || accessor.component == GLBAccessor::ComponentType::UNSIGNED_SHORT || accessor.component == GLBAccessor::ComponentType::UNSIGNED_BYTE));
                if (accessor.component == GLBAccessor::ComponentType::UNSIGNED_INT) {
                    context.meshes[i].primitives[p].index.construct(accessor.buffer.Clone());
                } else if (accessor.component == GLBAccessor::ComponentType::UNSIGNED_SHORT) {
                    ByteBufferArrayView<const uint16_t> u16_view(accessor.buffer);
                    FixedByteBuffer u32_buffer(accessor.buffer.GetAllocator(), sizeof(uint32_t) * u16_view.GetLength());
                    ByteBufferArrayView<uint32_t> u32_view(u32_buffer);
                    for (uint64_t e = 0; e < u16_view.GetLength(); ++e) {
                        u32_view[e] = u16_view[e];
                    }
                    context.meshes[i].primitives[p].index.construct(std::move(u32_buffer));
                } else {
                    ByteBufferArrayView<const uint8_t> u8_view(accessor.buffer);
                    FixedByteBuffer u32_buffer(accessor.buffer.GetAllocator(), sizeof(uint32_t) * u8_view.GetLength());
                    ByteBufferArrayView<uint32_t> u32_view(u32_buffer);
                    for (uint64_t e = 0; e < u8_view.GetLength(); ++e) {
                        u32_view[e] = u8_view[e];
                    }
                    context.meshes[i].primitives[p].index.construct(std::move(u32_buffer));
                }
            }
            if (primitive.contains("material")) {
                RUNTIME_ASSERT(primitive["material"].is_number_unsigned() && primitive["material"].get<uint64_t>() < context.material_descs.size());
                context.meshes[i].primitives[p].material = primitive["material"].get<int32_t>();
            }
            if (primitive.contains("mode")) {
                RUNTIME_ASSERT(primitive["mode"].is_number_unsigned() && primitive["mode"].get<uint32_t>() < static_cast<uint32_t>(GLBMesh::GLBPrimitive::Topology::TOPOLOGY_SIZE));
                context.meshes[i].primitives[p].topology = static_cast<GLBMesh::GLBPrimitive::Topology>(primitive["mode"].get<uint32_t>());
                RUNTIME_ASSERT(context.meshes[i].primitives[p].topology == GLBMesh::GLBPrimitive::Topology::TRIANGLES); // TODO: add other topology support
            }
            RUNTIME_ASSERT(primitive.contains("attributes") && primitive["attributes"].is_object());
            const auto& attrs = primitive["attributes"];
            uint32_t expected_vertex_count = 0;
            for (const auto& [key, acc] : attrs.items()) {
                RUNTIME_ASSERT(acc.is_number_unsigned() && acc.get<uint64_t>() < context.accessors.size());
                LDEBUG("\tFound attribute {}", key);
                auto& accessor = context.accessors[acc.get<uint64_t>()];
                if (key == "POSITION") {
                    RUNTIME_ASSERT(!context.meshes[i].primitives[p].position.available());
                    RUNTIME_ASSERT(accessor.type == "VEC3" && accessor.component == GLBAccessor::ComponentType::FLOAT && accessor.normalized == false);
                    context.meshes[i].primitives[p].position.construct(accessor.buffer.Clone());
                    attr_exists_info |= kAttrPosExistsMask;
                } else if (key == "NORMAL") {
                    RUNTIME_ASSERT(!context.meshes[i].primitives[p].normal.available());
                    RUNTIME_ASSERT(accessor.type == "VEC3" && accessor.component == GLBAccessor::ComponentType::FLOAT && accessor.normalized == false);
                    context.meshes[i].primitives[p].normal.construct(accessor.buffer.Clone());
                    attr_exists_info |= kAttrNormalExistsMask;
                } else if (key == "TANGENT") {
                    RUNTIME_ASSERT(!context.meshes[i].primitives[p].tangent.available());
                    RUNTIME_ASSERT(accessor.type == "VEC4" && accessor.component == GLBAccessor::ComponentType::FLOAT && accessor.normalized == false);
                    context.meshes[i].primitives[p].tangent.construct(accessor.buffer.Clone());
                    attr_exists_info |= kAttrTangentExistsMask;
                } else if (key == "TEXCOORD_0") {
                    place_normalized_uv(accessor, context.meshes[i].primitives[p].uv0);
                    attr_exists_info |= kAttrTexcoord0ExistsMask;
                } else if (key == "TEXCOORD_1") {
                    place_normalized_uv(accessor, context.meshes[i].primitives[p].uv1);
                    attr_exists_info |= kAttrTexcoord1ExistsMask;
                } else if (key == "COLOR_0") {
                    place_normalized_color(accessor, context.meshes[i].primitives[p].color0);
                    attr_exists_info |= kAttrColor0ExistsMask;
                } else if (key == "COLOR_1") {
                    place_normalized_color(accessor, context.meshes[i].primitives[p].color1);
                    attr_exists_info |= kAttrColor1ExistsMask;
                } else if (key == "TEXCOORD_2") {
                    place_normalized_uv(accessor, context.meshes[i].primitives[p].uv2);
                    attr_exists_info |= kAttrTexcoord2ExistsMask;
                } else if (key == "TEXCOORD_3") {
                    place_normalized_uv(accessor, context.meshes[i].primitives[p].uv3);
                    attr_exists_info |= kAttrTexcoord3ExistsMask;
                } else {
                    LWARN("Unsupported vertex attr {}, ignored", key);
                    continue;
                }
                if (expected_vertex_count == 0) expected_vertex_count = accessor.count;
                else RUNTIME_ASSERT(accessor.count == expected_vertex_count);
                LDEBUG("\t\tType: {} | Component: {}", accessor.type, GLBAccessor::ParseComponentTypeToString(accessor.component));
            }
            auto& cur_prim = context.meshes[i].primitives[p];
            RUNTIME_ASSERT(attr_exists_info & kAttrPosExistsMask);
            if (!(attr_exists_info & kAttrIndexExistsMask)) {
                LDEBUG("\tGenerating sequential indices ({} vertices)", expected_vertex_count);
                FixedByteBuffer u32_buffer(context.allocator, sizeof(uint32_t) * expected_vertex_count);
                ByteBufferArrayView<uint32_t> u32_view(u32_buffer);
                for (uint32_t e = 0; e < expected_vertex_count; ++e) u32_view[e] = e;
                context.meshes[i].primitives[p].index.construct(std::move(u32_buffer));
            }
            {
                auto [center, extents] = generate_aabb(cur_prim.position.get(), cur_prim.index.get());
                cur_prim.aabb_center = center;
                cur_prim.aabb_extents = extents;
            }
            constexpr uint32_t kTangentReqMask = kAttrPosExistsMask | kAttrNormalExistsMask | kAttrTexcoord0ExistsMask;
            if (cur_prim.topology == GLBMesh::GLBPrimitive::Topology::TRIANGLES && (attr_exists_info & (kTangentReqMask | kAttrTangentExistsMask)) == kTangentReqMask) {
                ByteBufferArrayView<uint32_t> indices(cur_prim.index.get(), 0, cur_prim.index.get().GetReadLimit() / sizeof(uint32_t));
                ByteBufferArrayView<float> positions(cur_prim.position.get(), 0, cur_prim.position.get().GetReadLimit() / sizeof(float));
                ByteBufferArrayView<float> uv0(cur_prim.uv0.get(), 0, cur_prim.uv0.get().GetReadLimit() / sizeof(float));
                ByteBufferArrayView<float> normal(cur_prim.normal.get(), 0, cur_prim.normal.get().GetReadLimit() / sizeof(float));
                RUNTIME_ASSERT(indices.GetLength() % 3 == 0);
                cur_prim.tangent.construct(context.allocator, sizeof(XMFLOAT4) * expected_vertex_count);
                ByteBufferArrayView<XMFLOAT4> tangent(cur_prim.tangent.get(), 0, expected_vertex_count);
                std::vector<XMVECTOR> tan_sum(expected_vertex_count, XMVectorZero());
                std::vector<XMVECTOR> bitan_sum(expected_vertex_count, XMVectorZero());
                for (uint32_t k = 0; k < indices.GetLength(); k += 3) {
                    uint32_t ia = indices[k], ib = indices[k + 1], ic = indices[k + 2];
                    XMVECTOR a = XMLoadFloat3(reinterpret_cast<const XMFLOAT3*>(&positions[ia * 3]));
                    XMVECTOR b = XMLoadFloat3(reinterpret_cast<const XMFLOAT3*>(&positions[ib * 3]));
                    XMVECTOR c = XMLoadFloat3(reinterpret_cast<const XMFLOAT3*>(&positions[ic * 3]));
                    float du0 = uv0[ib * 2] - uv0[ia * 2], dv0 = uv0[ib * 2 + 1] - uv0[ia * 2 + 1];
                    float du1 = uv0[ic * 2] - uv0[ia * 2], dv1 = uv0[ic * 2 + 1] - uv0[ia * 2 + 1];
                    float D = du0 * dv1 - du1 * dv0;
                    if (std::abs(D) < 1e-8f) continue;
                    float inv_D = 1.0f / D;
                    XMVECTOR e0 = XMVectorSubtract(b, a);
                    XMVECTOR e1 = XMVectorSubtract(c, a);
                    XMVECTOR T = XMVectorScale(XMVectorSubtract(XMVectorScale(e0, dv1), XMVectorScale(e1, dv0)), inv_D);
                    XMVECTOR B = XMVectorScale(XMVectorSubtract(XMVectorScale(e1, du0), XMVectorScale(e0, du1)), inv_D);
                    tan_sum[ia] = XMVectorAdd(tan_sum[ia], T);
                    tan_sum[ib] = XMVectorAdd(tan_sum[ib], T);
                    tan_sum[ic] = XMVectorAdd(tan_sum[ic], T);
                    bitan_sum[ia] = XMVectorAdd(bitan_sum[ia], B);
                    bitan_sum[ib] = XMVectorAdd(bitan_sum[ib], B);
                    bitan_sum[ic] = XMVectorAdd(bitan_sum[ic], B);
                }
                for (uint32_t v = 0; v < expected_vertex_count; ++v) {
                    XMVECTOR N = XMVector3Normalize(XMLoadFloat3(reinterpret_cast<const XMFLOAT3*>(&normal[v * 3])));
                    XMVECTOR T = tan_sum[v];
                    XMVECTOR ortho_T = XMVectorSubtract(T, XMVectorMultiply(XMVector3Dot(T, N), N));
                    XMFLOAT4 out_tan {};
                    if (XMVectorGetX(XMVector3LengthSq(ortho_T)) > 1e-12f) {
                        XMVECTOR T1 = XMVector3Normalize(ortho_T);
                        float r = XMVectorGetX(XMVector3Dot(XMVector3Cross(N, T1), bitan_sum[v]));
                        XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(&out_tan), T1);
                        out_tan.w = (r < 0.0f) ? 1.0f : -1.0f;
                    } else {
                        XMFLOAT3 nf;
                        XMStoreFloat3(&nf, N);
                        XMVECTOR ref = (std::abs(nf.x) < 0.9f) ? XMVectorSet(1.0f, 0.0f, 0.0f, 0.0f) : XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
                        XMVECTOR fallback_T = XMVector3Normalize(XMVector3Cross(N, ref));
                        XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(&out_tan), fallback_T);
                        out_tan.w = 1.0f;
                    }
                    tangent[v] = out_tan;
                }
            }
        }
    }
}

void ParseTextures(const json& root, GLBContext& context) {
    auto verify_sampler_field = [](const json& sampler, const std::string& key) -> std::optional<uint32_t> {
        if (sampler.contains(key)) {
            RUNTIME_ASSERT(sampler[key].is_number_unsigned());
            return sampler[key].get<uint32_t>();
        }
        return std::nullopt;
    };
    PrismModelSerialize::PrismModelSamplerDesc default_sampler {
        .mag = PrismModelSerialize::PrismModelSamplerDesc::Filter::LINEAR,
        .min = PrismModelSerialize::PrismModelSamplerDesc::Filter::LINEAR,
        .wrap_s = PrismModelSerialize::PrismModelSamplerDesc::Wrap::REPEAT,
        .wrap_t = PrismModelSerialize::PrismModelSamplerDesc::Wrap::REPEAT
    };
    context.sampler_descs.push_back(default_sampler);
    if (root.contains("images")) {
        RUNTIME_ASSERT(root["images"].is_array());
        const auto& images = root["images"];
        for (uint64_t i = 0; i < images.size(); ++i) {
            const auto& image = images[i];
            RUNTIME_ASSERT(image.is_object());
            RUNTIME_ASSERT(image.contains("bufferView") && image["bufferView"].is_number_unsigned() && image["bufferView"].get<uint64_t>() < context.buffer_views.size());
            RUNTIME_ASSERT(image.contains("mimeType") && image["mimeType"].is_string());
            LDEBUG("Parsing image '{}' (mimetype {}) of model {}", ParseName(image, "name"), image["mimeType"].get<std::string>(), context.path);
            const auto& view = context.buffer_views[image["bufferView"].get<uint64_t>()];
            RUNTIME_ASSERT(view.stride == 0);
            auto mime = GLBImage::ParseMimeType(image["mimeType"]);
            FixedByteBuffer raw_buffer(context.allocator, view.length);
            memcpy(raw_buffer.Data(), &context.bin_view[view.offset], view.length);
            context.images.emplace_back(std::move(raw_buffer), mime);
        }
    }
    if (root.contains("samplers")) {
        RUNTIME_ASSERT(root["samplers"].is_array());
        const auto& samplers = root["samplers"];
        for (uint64_t i = 0; i < samplers.size(); ++i) {
            const auto& sampler = samplers[i];
            RUNTIME_ASSERT(sampler.is_object());
            PrismModelSerialize::PrismModelSamplerDesc desc = default_sampler;
            auto parse_filter = [&](const std::string& field, PrismModelSerialize::PrismModelSamplerDesc::Filter& ft) {
                auto opt = verify_sampler_field(sampler, field);
                if (opt) ft = GLBTexture::ParseFilter(opt.value());
            };
            auto parse_wrap = [&](const std::string& field, PrismModelSerialize::PrismModelSamplerDesc::Wrap& wr) {
                auto opt = verify_sampler_field(sampler, field);
                if (opt) wr = GLBTexture::ParseWrap(opt.value());
            };
            parse_filter("magFilter", desc.mag);
            parse_filter("minFilter", desc.min);
            parse_wrap("wrapS", desc.wrap_s);
            parse_wrap("wrapT", desc.wrap_t);
            context.sampler_descs.push_back(desc);
        }
    }
    if (root.contains("textures")) {
        RUNTIME_ASSERT(root["textures"].is_array());
        const auto& textures = root["textures"];
        context.textures.resize(textures.size());
        for (uint64_t i = 0; i < textures.size(); ++i) {
            const auto& texture = textures[i];
            RUNTIME_ASSERT(texture.is_object());
            if (texture.contains("source")) {
                RUNTIME_ASSERT(texture["source"].is_number_unsigned() && texture["source"].get<uint64_t>() < context.images.size());
                context.textures[i].image = texture["source"].get<uint32_t>();
            }
            if (texture.contains("sampler")) {
                RUNTIME_ASSERT(texture["sampler"].is_number_unsigned() && texture["sampler"].get<uint64_t>() + 1 < context.sampler_descs.size());
                context.textures[i].sampler = texture["sampler"].get<uint32_t>() + 1;
            }
        }
    }
}

void ParseMaterials(const json& materials, GLBContext& context) {
    context.material_descs.resize(materials.size());
    auto parse_tex_info = [](const json& upper, const std::string& key, GLBContext& context,
                auto& dst_index, auto& dst_texcoord_index, auto& dst_sampler_index, uint8_t usage) {
        if (upper.contains(key)) {
            RUNTIME_ASSERT(upper[key].is_object());
            const auto& tex_info = upper[key];
            RUNTIME_ASSERT(tex_info.contains("index") && tex_info["index"].is_number_unsigned() && tex_info["index"].get<uint64_t>() < context.textures.size());
            const auto& glb_tex = context.textures[tex_info["index"].get<uint64_t>()];
            RUNTIME_ASSERT(glb_tex.sampler < context.sampler_descs.size());
            dst_sampler_index = glb_tex.sampler;
            if (glb_tex.image != kInvalidU32) {
                RUNTIME_ASSERT(glb_tex.image < context.images.size());
                dst_index = glb_tex.image;
                context.images[dst_index].usage |= usage;
            }
            if (tex_info.contains("texCoord")) {
                RUNTIME_ASSERT(tex_info["texCoord"].is_number_unsigned());
                dst_texcoord_index = tex_info["texCoord"].get<uint32_t>();
            }
        }
    };
    for (uint64_t i = 0; i < materials.size(); ++i) {
        const auto& material = materials[i];
        RUNTIME_ASSERT(material.is_object());
        LDEBUG("Parsing material '{}' of model {}", ParseName(material, "name"), context.path);
        auto& material_desc = context.material_descs[i];
        if (material.contains("pbrMetallicRoughness")) {
            const auto& pbr = material["pbrMetallicRoughness"];
            RUNTIME_ASSERT(pbr.is_object());
            if (pbr.contains("baseColorFactor")) {
                RUNTIME_ASSERT(pbr["baseColorFactor"].is_array() && pbr["baseColorFactor"].size() == 4);
                for (uint64_t j = 0; j < 4; ++j) {
                    RUNTIME_ASSERT(pbr["baseColorFactor"][j].is_number());
                    material_desc.base_color_factor[j] = pbr["baseColorFactor"][j].get<float>();
                }
            }
            parse_tex_info(pbr, "baseColorTexture", context,
                material_desc.base_color_image_index,
                material_desc.base_color_texcoord_index,
                material_desc.base_color_image_sampler_index,
                GLBImage::USAGE_BASE_COLOR
            );
            parse_tex_info(pbr, "metallicRoughnessTexture", context,
                material_desc.metallic_roughness_image_index,
                material_desc.metallic_roughness_texcoord_index,
                material_desc.metallic_roughness_image_sampler_index,
                GLBImage::USAGE_METALLIC_ROUGHNESS
            );
            if (pbr.contains("metallicFactor")) {
                RUNTIME_ASSERT(pbr["metallicFactor"].is_number());
                material_desc.metallic_factor = pbr["metallicFactor"].get<float>();
            }
            if (pbr.contains("roughnessFactor")) {
                RUNTIME_ASSERT(pbr["roughnessFactor"].is_number());
                material_desc.roughness_factor = pbr["roughnessFactor"].get<float>();
            }
        }
        parse_tex_info(material, "normalTexture", context,
            material_desc.normal_image_index,
            material_desc.normal_texcoord_index,
            material_desc.normal_image_sampler_index,
            GLBImage::USAGE_NORMAL
        );
        if (material.contains("normalTexture") && material["normalTexture"].contains("scale")) {
            RUNTIME_ASSERT(material["normalTexture"]["scale"].is_number());
            material_desc.normal_scale = material["normalTexture"]["scale"].get<float>();
        }
        parse_tex_info(material, "occlusionTexture", context,
            material_desc.occlusion_image_index,
            material_desc.occlusion_texcoord_index,
            material_desc.occlusion_image_sampler_index,
            GLBImage::USAGE_OCCLUSION
        );
        if (material.contains("occlusionTexture") && material["occlusionTexture"].contains("strength")) {
            RUNTIME_ASSERT(material["occlusionTexture"]["strength"].is_number());
            material_desc.occlusion_strength = material["occlusionTexture"]["strength"].get<float>();
        }
        parse_tex_info(material, "emissiveTexture", context,
            material_desc.emissive_image_index,
            material_desc.emissive_texcoord_index,
            material_desc.emissive_image_sampler_index,
            GLBImage::USAGE_EMISSIVE
        );
        if (material.contains("emissiveFactor")) {
            RUNTIME_ASSERT(material["emissiveFactor"].is_array() && material["emissiveFactor"].size() == 3);
            for (uint64_t j = 0; j < 3; ++j) {
                RUNTIME_ASSERT(material["emissiveFactor"][j].is_number());
                material_desc.emissive_factor[j] = material["emissiveFactor"][j].get<float>();
            }
        }
        if (material.contains("alphaMode")) {
            RUNTIME_ASSERT(material["alphaMode"].is_string());
            const std::string& alpha_mode = material["alphaMode"];
            if (alpha_mode == "OPAQUE") material_desc.alpha_mode = static_cast<uint32_t>(AlphaMode::A_OPAQUE);
            else if (alpha_mode == "MASK") material_desc.alpha_mode = static_cast<uint32_t>(AlphaMode::A_MASK);
            else if (alpha_mode == "BLEND") material_desc.alpha_mode = static_cast<uint32_t>(AlphaMode::A_BLEND);
            else LFATAL("Unsupported alphaMode {}", alpha_mode);
        }
        if (material.contains("alphaCutoff")) {
            RUNTIME_ASSERT(material["alphaCutoff"].is_number());
            material_desc.alpha_cutoff = material["alphaCutoff"].get<float>();
        }
        if (material.contains("doubleSided")) {
            RUNTIME_ASSERT(material["doubleSided"].is_boolean());
            material_desc.double_sided = material["doubleSided"].get<bool>() ? 1u : 0u;
        }
    }
}

void ParseExtensions(const json& extensions, GLBContext& context) {
    if (!extensions.contains("KHR_lights_punctual")) return;
    RUNTIME_ASSERT(extensions["KHR_lights_punctual"].is_object());
    const auto& khr_lights_punctual = extensions["KHR_lights_punctual"];
    if (!khr_lights_punctual.contains("lights")) return;
    RUNTIME_ASSERT(khr_lights_punctual["lights"].is_array());
    const auto& lights = khr_lights_punctual["lights"];
    using LightType = PrismModelSerialize::PrismModelLightDesc::Type;
    context.lights.resize(lights.size());
    for (auto [i, light] : JointForEach(lights)) {
        RUNTIME_ASSERT(light.is_object() && light.contains("type") && light["type"].is_string());
        context.lights[i] = {
            .uid = 0,
            .color = { 1.0f, 1.0f, 1.0f },
            .intensity = 1.0f,
            .direction = { 0.0f, 0.0f, -1.0f },
            .range = 0.0f,
            .position = { 0.0f, 0.0f, 0.0f },
            .type = LightType::DIRECTIONAL_CAST,
            .inner_cone_angle = 0.0f,
            .outer_cone_angle = XM_PIDIV4,
            .cast_shadow = 1u
        };
        const std::string& type = light["type"];
        if (type == "directional") context.lights[i].type = LightType::DIRECTIONAL_CAST;
        else if (type == "point") context.lights[i].type = LightType::POINT_CAST;
        else if (type == "spot") context.lights[i].type = LightType::SPOT_CAST;
        else LFATAL("Unsupported KHR_lights_punctual type {}", type);
        if (light.contains("color")) {
            const auto& color = light["color"];
            RUNTIME_ASSERT(color.is_array() && color.size() == 3 && color[0].is_number() && color[1].is_number() && color[2].is_number());
            context.lights[i].color[0] = color[0];
            context.lights[i].color[1] = color[1];
            context.lights[i].color[2] = color[2];
        }
        if (light.contains("intensity")) {
            const auto& intensity = light["intensity"];
            RUNTIME_ASSERT(intensity.is_number());
            context.lights[i].intensity = intensity;
        }
        if (light.contains("range") && context.lights[i].type != LightType::DIRECTIONAL_CAST) {
            const auto& range = light["range"];
            RUNTIME_ASSERT(range.is_number());
            context.lights[i].range = range;
        }
        if (type == "spot" && light.contains("spot")) {
            RUNTIME_ASSERT(light["spot"].is_object());
            const auto& spot = light["spot"];
            if (spot.contains("innerConeAngle")) {
                RUNTIME_ASSERT(spot["innerConeAngle"].is_number());
                context.lights[i].inner_cone_angle = spot["innerConeAngle"];
            }
            if (spot.contains("outerConeAngle")) {
                RUNTIME_ASSERT(spot["outerConeAngle"].is_number());
                context.lights[i].outer_cone_angle = spot["outerConeAngle"];
            }
        }
    }
}