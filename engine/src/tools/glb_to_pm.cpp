#pragma once
#include "../../include/utils.h"
#include "../../include/io/alloc.h"
#include "../../include/io/buffer.h"
#include "../../include/io/model.h"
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

    ByteBuffer buffer;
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
        ILLGAL_TYPE
    };

    static MimeType ParseMimeType(const std::string& mime) {
        if (mime == "image/jpeg") return MimeType::JPEG;
        if (mime == "image/png") return MimeType::PNG;
        LFATAL("Unsupported Image MimeType {}", mime);
        return MimeType::ILLGAL_TYPE;
    }

    ByteBuffer raw_buffer;
    MimeType type { MimeType::ILLGAL_TYPE };
};

struct GLBTexture {
    static SamplerDesc::Filter ParseFilter(uint32_t filter) {
        switch (filter) {
            case 9728: return SamplerDesc::Filter::NEAREST;
            case 9729: return SamplerDesc::Filter::LINEAR;
            case 9984: return SamplerDesc::Filter::NEAREST_MIPMAP_NEAREST;
            case 9985: return SamplerDesc::Filter::LINEAR_MIPMAP_NEAREST;
            case 9986: return SamplerDesc::Filter::NEAREST_MIPMAP_LINEAR;
            case 9987: return SamplerDesc::Filter::LINEAR_MIPMAP_LINEAR;
            default: LFATAL("Unrecognized Sampler Filter: {}", filter);
        }
        return SamplerDesc::Filter::FILTER_SIZE;
    }

    static SamplerDesc::Wrap ParseWrap(uint32_t wrap) {
        switch (wrap) {
            case 33071: return SamplerDesc::Wrap::CLAMP_TO_EDGE;
            case 33648: return SamplerDesc::Wrap::MIRRORED_REPEAT;
            case 10497: return SamplerDesc::Wrap::REPEAT;
            default: LFATAL("Unrecognized Sampler Wrap: {}", wrap);
        }
        return SamplerDesc::Wrap::WRAP_SIZE;
    }


    uint32_t image { 0 };
    uint32_t sampler { 0 };
};

Mat4DFP32 BuildGLBMatrix(const Vec3DFP32& t, const Vec4DFP32& r, const Vec3DFP32& s) {
    XMMATRIX S = XMMatrixScalingFromVector(XMLoadFloat3(reinterpret_cast<const XMFLOAT3 *>(&t)));
    XMMATRIX R = XMMatrixRotationQuaternion(XMLoadFloat4(reinterpret_cast<const XMFLOAT4 *>(&r)));
    XMMATRIX T = XMMatrixTranslationFromVector(XMLoadFloat3(reinterpret_cast<const XMFLOAT3 *>(&s)));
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
        int32_t material { -1 };
        lazy<ByteBuffer> position;
        lazy<ByteBuffer> normal;
        lazy<ByteBuffer> tangent;
        lazy<ByteBuffer> uv0;
        lazy<ByteBuffer> uv1;
        lazy<ByteBuffer> color0;
        lazy<ByteBuffer> index;
        lazy<ByteBuffer> color1;
        lazy<ByteBuffer> uv2;
        lazy<ByteBuffer> uv3;
    };

    std::vector<GLBPrimitive> primitives;
};

struct GLBNode {
    std::string name {};
    Mat4DFP32 trs {};
    std::vector<uint64_t> children {};
    GLBMesh* mesh;
};

struct GLBContext {
    std::string path;
    TLSFAllocator<HeapAllocator>& allocator;
    ByteBufferArrayView<uint8_t> bin_view;
    std::vector<GLBBufferView> buffer_views;
    std::vector<GLBAccessor> accessors;
    std::vector<GLBNode> nodes;
    std::vector<GLBMesh> meshes;
    std::vector<GLBImage> images;
    std::vector<GLBTexture> textures;
    std::vector<SamplerDesc> sampler_descs;
    std::vector<MaterialDesc> material_descs;
};

struct PMContext {
    TLSFAllocator<HeapAllocator>& allocator;
    struct Mesh {
        std::vector<ByteBuffer> position;
        std::vector<ByteBuffer> indices;
        std::vector<ByteBuffer> uv0;
        std::vector<ByteBuffer> uv1;
        std::vector<ByteBuffer> normal;
        std::vector<ByteBuffer> tangent;
        std::vector<ByteBuffer> color0;
        std::vector<ByteBuffer> uv2;
        std::vector<ByteBuffer> uv3;
        std::vector<ByteBuffer> color1;
    } mesh;
    std::vector<EncodedPixels> textures;
    std::vector<PrimitiveDesc> primitive_desc;
    std::vector<SamplerDesc> sampler_desc;
    std::vector<MaterialDesc> material_desc;
};

void ParseNodes(const json& nodes, GLBContext& context);
void ParseBufferViews(const json& root, GLBContext& context);
void ParseAccessors(const json& accessors, GLBContext& context);
void ParseTextures(const json& root, GLBContext& context);
void ParseMeshes(const json& meshes, GLBContext& context);
void ParseMaterials(const json& materials, GLBContext& context);

int main(int argc, char** argv) {
    microtrace::common_output_trait_with_console_and_file::configure(-1, _fileno(stdout));
    ParametersResolver param_resolver(argc, argv);
    const char* input_path;
    const char* output_path;
    std::string default_texture_path;
    param_resolver.BindResolveTarget(input_path, "--input", true, "Usage: --input /path/to/input/file.glb");
    param_resolver.BindResolveTarget(output_path, "--output", true, "Usage: --output /path/to/output/file.pm");
    param_resolver.BindResolveTarget(default_texture_path, "--default-texture", true, "Usage: --default-texture /path/to/default/texture.jpg or .png");
    param_resolver.Resolve();
    std::ifstream input(input_path, std::ios::in | std::ios::binary);
    std::ofstream output(output_path, std::ios::out | std::ios::binary);
    std::ifstream default_tex(default_texture_path, std::ios::in | std::ios::binary);
    RUNTIME_ASSERT(input.good());
    RUNTIME_ASSERT(output.good());
    RUNTIME_ASSERT(default_tex.good());
    TLSFAllocator<HeapAllocator> allocator(TLSFAllocatorProfile{ .Total = 64 * 1024 * 1024, .Alignment = 16, .SecondLevelLog2 = 5 });
    auto opbuffer = ReadFileIntoBuffer(allocator, input_path);
    ByteBuffer& buffer = opbuffer.value();
    ByteBufferInputStreamView buffer_istream(buffer);
    GLBHeader header;
    if (!buffer_istream.Fetch(header) || header.magic != 0x46546C67 || header.version != 0x02) {
        LFATAL("Cannot parse GLB model {}: file is illegal", input_path);
    }
    ChunkHeader json_header;
    if (!buffer_istream.Fetch(json_header) || json_header.magic != 0x4E4F534A) {
        LFATAL("Cannot parse GLB model {}: first chunk must be json chunk", input_path);
    }
    std::string_view json_view(reinterpret_cast<const char *>(&buffer_istream.AtRead()), json_header.length);
    buffer_istream.ReadPosition() += json_header.length;
    ChunkHeader bin_header;
    if (!buffer_istream.Fetch(bin_header) || bin_header.magic != 0x004E4942) {
        LFATAL("Cannot parse GLB model {}: second chunk must be bin chunk", input_path);
    }
    GLBContext context { .path = input_path, .allocator = allocator, .bin_view = ByteBufferArrayView<uint8_t> { buffer, buffer_istream.ReadPosition(), buffer.GetLimit() } };
    auto default_tex_img = ReadFileIntoBuffer(allocator, default_texture_path).value();
    auto default_tex_mime = GLBImage::MimeType::ILLGAL_TYPE;
    if (default_texture_path.ends_with(".jpg") || default_texture_path.ends_with(".jpeg")) {
        default_tex_mime = GLBImage::MimeType::JPEG;
    } else if (default_texture_path.ends_with(".png")) {
        default_tex_mime = GLBImage::MimeType::PNG;
    } else {
        LFATAL("Unsupported default texture file format: ", default_texture_path);
    }
    context.images.emplace_back(std::move(default_tex_img), default_tex_mime);
    const json json = json::parse(json_view);
    const auto& scene = json["scenes"][0];
    RUNTIME_ASSERT(json.contains("nodes") && json["nodes"].is_array());
    const auto& nodes = json["nodes"];
    RUNTIME_ASSERT(json.contains("accessors") && json["accessors"].is_array());
    const auto& accessors = json["accessors"];
    RUNTIME_ASSERT(json.contains("meshes") && json["meshes"].is_array());
    const auto& meshes = json["meshes"];
    RUNTIME_ASSERT(json.contains("meshes") && json["meshes"].is_array());
    const auto& materials = json["materials"];
    RUNTIME_ASSERT(json.contains("meshes") && json["materials"].is_array());
    ParseBufferViews(json, context);
    ParseAccessors(json["accessors"], context);
    ParseMeshes(meshes, context);
    ParseNodes(nodes, context);
    ParseTextures(json, context);
    ParseMaterials(materials, context);
    
}

void ParseBufferViews(const json& root, GLBContext& context) {
    if (!root.contains("buffers")) return;
    const auto& buffers = root["buffers"];
    RUNTIME_ASSERT(buffers.is_array() && buffers.size() == 1);
    RUNTIME_ASSERT(root.contains("bufferViews") && root["bufferViews"].is_array() && root["bufferViews"].size() >= 1);
    const auto& buffer_views = root["bufferViews"];
    context.buffer_views.resize(buffer_views.size());
    for (uint64_t i = 0; i < buffer_views.size(); ++i) {
        const auto& buffer_view = buffer_views[i];
        RUNTIME_ASSERT(buffer_view.contains("buffer") && buffer_view["buffer"].is_number_integer() && buffer_view["buffer"] == 0);
        RUNTIME_ASSERT(buffer_view.contains("byteLength") && buffer_view["byteLength"].is_number_integer());
        context.buffer_views[i].index = buffer_view["buffer"];
        context.buffer_views[i].length = buffer_view["byteLength"];
        if (buffer_view.contains("byteStride")) {
            RUNTIME_ASSERT(buffer_view["byteStride"].is_number_integer());
            context.buffer_views[i].stride = buffer_view["byteStride"];
        } else context.buffer_views[i].stride = 1;
        if (buffer_view.contains("byteOffset")) {
            RUNTIME_ASSERT(buffer_view["byteOffset"].is_number_integer());
            context.buffer_views[i].offset = buffer_view["byteOffset"];
        } else context.buffer_views[i].offset = 0;
        if (buffer_view.contains("target")) {
            RUNTIME_ASSERT(buffer_view["target"].is_number_integer());
            context.buffer_views[i].target = buffer_view["target"];
        } else context.buffer_views[i].target = 0;
    }
}

void ParseAccessors(const json& accessors, GLBContext& context) {
    for (uint64_t i = 0; i < accessors.size(); ++i) {
        const auto& accessor = accessors[i];
        RUNTIME_ASSERT(accessor.contains("count") && accessor["count"].is_number_integer());
        RUNTIME_ASSERT(accessor.contains("componentType") && accessor["componentType"].is_number_integer());
        RUNTIME_ASSERT(accessor.contains("type") && accessor["type"].is_string());
        const uint32_t comp_size = GLBAccessor::ParseComponentType(static_cast<GLBAccessor::ComponentType>(static_cast<uint32_t>(accessor["componentType"])));
        const uint32_t type_size = GLBAccessor::ParseAccessType(accessor["type"]);
        const uint32_t count = accessor["count"];
        ByteBuffer buffer(context.allocator, count * comp_size * type_size);
        memset(buffer.Data(), 0, buffer.GetLimit());
        ByteBufferArrayView<uint8_t> view(buffer, 0, buffer.GetLimit());
        if (accessor.contains("bufferView")) {
            RUNTIME_ASSERT(accessor["bufferView"].is_number_integer());
            auto& buffer_view = context.buffer_views[accessor["bufferView"]];
            for (uint64_t j = 0; j < buffer_view.length; j += buffer_view.stride) {
                view[j] = context.bin_view[buffer_view.offset + j];
            }
        }
        if (accessor.contains("sparse")) {
            const auto& sparse = accessor["sparse"];
            RUNTIME_ASSERT(sparse.is_object());
            RUNTIME_ASSERT(sparse.contains("count") && sparse["count"].is_number_integer());
            const uint32_t sparse_count = sparse["count"];
            RUNTIME_ASSERT(sparse.contains("indices") && sparse["indices"].is_array() && sparse["indices"].size() == sparse_count);
            RUNTIME_ASSERT(sparse.contains("values") && sparse["values"].is_array() && sparse["values"].size() == sparse_count);
            const auto& indices = sparse["indices"];
            const auto& values = sparse["values"];
            RUNTIME_ASSERT(indices.contains("bufferView") && indices["bufferView"].is_number_integer());
            RUNTIME_ASSERT(indices.contains("componentType") && indices["componentType"].is_number_integer());
            RUNTIME_ASSERT(!indices.contains("byteOffset") || (indices.contains("byteOffset") && indices["byteOffset"].is_number_integer()));
            const uint32_t i_buffer_view = indices["bufferView"];
            const uint32_t i_offset = indices.contains("byteOffset") ? indices["byteOffset"].get<uint32_t>() : 0;
            const uint32_t i_stride = GLBAccessor::ParseComponentType(static_cast<GLBAccessor::ComponentType>(static_cast<uint32_t>(indices["componentType"])));
            RUNTIME_ASSERT(values.contains("bufferView") && values["bufferView"].is_number_integer());
            RUNTIME_ASSERT(!values.contains("byteOffset") || (values.contains("byteOffset") && values["byteOffset"].is_number_integer()));
            const uint32_t v_buffer_view = values["bufferView"];
            const uint32_t v_offset = values.contains("byteOffset") ? values["byteOffset"].get<uint32_t>() : 0;
            const auto& i_view = context.buffer_views[i_buffer_view];
            const auto& v_view = context.buffer_views[v_buffer_view];
            for (uint64_t j = sparse_count; j < sparse_count; ++j) {
                uint32_t index {};
                memcpy(&index, &context.bin_view[i_view.offset + i_offset + j * i_stride], i_stride);
                memcpy(&view[index], &context.bin_view[v_view.offset + v_offset + j * comp_size], comp_size);
            }
        }
        bool normalized = accessor.contains("normalized") ? accessor["normalized"].get<bool>() : false;
        context.accessors.emplace_back(std::move(buffer), normalized, count, static_cast<GLBAccessor::ComponentType>(static_cast<uint32_t>(accessor["componentType"])), accessor["type"]);
    }

}

void ParseNodes(const json& nodes, GLBContext& context) {
    context.nodes.resize(nodes.size());
    for (uint64_t i = 0; i < nodes.size(); ++i) {
        const auto& node = nodes[i];
        context.nodes[i].name = node["name"];
        if (node.contains("mesh")) {
            RUNTIME_ASSERT(node["mesh"].is_number_integer());
            RUNTIME_ASSERT(node["mesh"].get<uint32_t>() < context.meshes.size());
            context.nodes[i].mesh = &context.meshes[node["mesh"].get<uint32_t>()];
        }
        if (node.contains("children")) {
            const auto& children = node["children"];
            RUNTIME_ASSERT(children.is_array());
            context.nodes[i].children.resize(children.size());
            for (uint64_t j = 0; j < children.size(); ++j) {
                RUNTIME_ASSERT(children[j].is_number_integer());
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
            } else if (node.contains("rotation")) {
                const auto& rotation = node["rotation"];
                RUNTIME_ASSERT(rotation.is_array() && rotation.size() == 4);
                for (uint64_t j = 0; j < 4; ++j) {
                    RUNTIME_ASSERT(rotation[j].is_number());
                    t[j] = rotation[j].get<float>();
                }
            } else if (node.contains("scale")) {
                const auto& scale = node["scale"];
                RUNTIME_ASSERT(scale.is_array() && scale.size() == 3);
                for (uint64_t j = 0; j < 3; ++j) {
                    RUNTIME_ASSERT(scale[j].is_number());
                    t[j] = scale[j].get<float>();
                }
            }
            context.nodes[i].trs = BuildGLBMatrix(t, r, s);
        }
    }
}

void ParseMeshes(const json& meshes, GLBContext& context) {
    context.meshes.resize(meshes.size());
    auto place_attr = [&](lazy<ByteBuffer>& target, uint32_t acc) {
        RUNTIME_ASSERT(!target.available());
        target.construct(context.accessors[acc].buffer);
    };
    for (uint64_t i = 0; i < meshes.size(); ++i) {
        const auto& primitives = meshes[i]["primitives"];
        context.meshes[i].primitives.resize(primitives.size());
        for (uint64_t p = 0; p < primitives.size(); ++p) {
            const auto& primitive = primitives[p];
            if (primitive.contains("indices")) {
                RUNTIME_ASSERT(primitive["indices"].is_number_integer());
                place_attr(context.meshes[i].primitives[p].index, primitive["indices"]);
            }
            if (primitive.contains("material")) {
                RUNTIME_ASSERT(primitive["material"].is_number_integer());
                context.meshes[i].primitives[p].material = primitive["material"];
            }
            if (primitives.contains("mode")) {
                RUNTIME_ASSERT(primitive["material"].is_number_integer() && primitive["material"].get<uint32_t>() <= static_cast<uint32_t>(GLBMesh::GLBPrimitive::Topology::TOPOLOGY_SIZE));
                context.meshes[i].primitives[p].topology = static_cast<GLBMesh::GLBPrimitive::Topology>(primitive["mode"].get<uint32_t>());
            }
            RUNTIME_ASSERT(primitive.contains("attributes") && primitive["attributes"].is_object());
            const auto& attrs = primitive["attributes"];
            for (const auto& [key, acc] : attrs.items()) {
                RUNTIME_ASSERT(acc.is_number_integer());
                if (key == "POSITION") {
                    place_attr(context.meshes[i].primitives[p].position, acc);
                } else if (key == "NORMAL") {
                    place_attr(context.meshes[i].primitives[p].normal, acc);
                } else if (key == "TANGENT") {
                    place_attr(context.meshes[i].primitives[p].tangent, acc);
                } else if (key == "TEXCOORD_0") {
                    place_attr(context.meshes[i].primitives[p].uv0, acc);
                } else if (key == "TEXCOORD_1") {
                    place_attr(context.meshes[i].primitives[p].uv1, acc);
                } else if (key == "COLOR_0") {
                    place_attr(context.meshes[i].primitives[p].color0, acc);
                } else if (key == "COLOR_1") {
                    place_attr(context.meshes[i].primitives[p].color1, acc);
                } else if (key == "TEXCOORD_2") {
                    place_attr(context.meshes[i].primitives[p].uv2, acc);
                } else if (key == "TEXCOORD_3") {
                    place_attr(context.meshes[i].primitives[p].uv3, acc);
                } else {
                    LFATAL("Unsupported vertex attr {}", key);
                }
            }
        }
    }
}

void ParseTextures(const json& root, GLBContext& context) {
    auto verify_sampler_field = [](const json& sampler, const std::string& key) -> std::optional<uint32_t> {
        if (sampler.contains(key)) {
            RUNTIME_ASSERT(sampler[key].is_number_integer());
            return sampler[key].get<uint32_t>();
        }
        return std::nullopt;;
    };
    RUNTIME_ASSERT(root.contains("images") && root["images"].is_array());
    const auto& images = root["images"];
    for (uint64_t i = 0; i < images.size(); ++i) {
        const auto& image = images[i];
        RUNTIME_ASSERT(image.contains("bufferView") && image["bufferView"].is_number_integer() && image["bufferView"].get<uint32_t>() < context.buffer_views.size());
        RUNTIME_ASSERT(image.contains("mimeType") && image["mimeType"].is_string());
        const auto& view = context.buffer_views[image["bufferView"]];
        auto mime = GLBImage::ParseMimeType(image["mimeType"]);
        ByteBuffer raw_buffer(context.allocator, view.length);
        ByteBufferArrayView<uint8_t> raw_buffer_view(raw_buffer, 0, raw_buffer.GetLimit());
        for (uint64_t b = 0; b < view.length; ++b) {
            raw_buffer_view[b] = context.bin_view[view.offset + b * view.stride];
        }
        context.images.emplace_back(std::move(raw_buffer), mime);
    }
    RUNTIME_ASSERT(root.contains("samplers") && root["samplers"].is_array());
    const auto& samplers = root["samplers"];
    SamplerDesc default_sampler {
        .mag = SamplerDesc::Filter::LINEAR,
        .min = SamplerDesc::Filter::LINEAR,
        .wrap_s = SamplerDesc::Wrap::REPEAT,
        .wrap_t = SamplerDesc::Wrap::REPEAT
    };
    context.sampler_descs.push_back(default_sampler);
    for (uint64_t i = 0; i < samplers.size(); ++i) {
        const auto& sampler = samplers[i];
        SamplerDesc desc = default_sampler;
        auto parse_filter = [&](const std::string& field, SamplerDesc::Filter& ft) {
            auto opt = verify_sampler_field(sampler, field);
            if (opt) ft = GLBTexture::ParseFilter(opt.value());
        };
        auto parse_wrap = [&](const std::string& field, SamplerDesc::Wrap& wr) {
            auto opt = verify_sampler_field(sampler, field);
            if (opt) wr = GLBTexture::ParseWrap(opt.value());
        };
        parse_filter("magFilter", desc.mag);
        parse_filter("minFilter", desc.min);
        parse_wrap("wrapS", desc.wrap_s);
        parse_wrap("wrapT", desc.wrap_t);
        context.sampler_descs.push_back(desc);
    }
    RUNTIME_ASSERT(root.contains("textures") && root["textures"].is_array());
    const auto& textures = root["textures"];
    context.textures.resize(textures.size());
    for (uint64_t i = 0; i < textures.size(); ++i) {
        const auto& texture = textures[i];
        if (texture.contains("source")) {
            RUNTIME_ASSERT(texture["source"].is_number_integer() && texture["source"].get<uint32_t>() + 1 < context.images.size());
            context.textures[i].image = texture["source"].get<uint32_t>() + 1;
        }
        if (texture.contains("sampler")) {
            RUNTIME_ASSERT(texture["sampler"].is_number_integer() && texture["sampler"].get<uint32_t>() + 1 < context.sampler_descs.size());
            context.textures[i].sampler = texture["sampler"].get<uint32_t>() + 1;
        }
    }
}

void ParseMaterials(const json& materials, GLBContext& context) {
    context.material_descs.resize(materials.size());
    auto parse_tex_info = [](const json& upper, const std::string& key, GLBContext& context,
                auto& dst_index, auto& dst_texcoord_index, auto& dst_sampler_index) {
        if (upper.contains(key)) {
            RUNTIME_ASSERT(upper[key].is_object());
            auto& tex_info = upper[key];
            RUNTIME_ASSERT(tex_info.contains("index") && tex_info["index"].is_number_integer() && tex_info["index"] < context.textures.size());
            dst_index = context.textures[tex_info["index"]].image;
            RUNTIME_ASSERT(dst_index < context.textures.size());
            dst_sampler_index = context.textures[tex_info["index"]].sampler;
            if (tex_info.contains("texCoord")) {
                RUNTIME_ASSERT(tex_info["texCoord"].is_number_integer());
                dst_texcoord_index = tex_info["texCoord"];
            }
        }
    };
    for (uint64_t i = 0; i < materials.size(); ++i) {
        const auto& material = materials[i];
        auto& material_desc = context.material_descs[i];
        if (material.contains("pbrMetallicRoughness")) {
            const auto& pbr = material["pbrMetallicRoughness"];
            RUNTIME_ASSERT(pbr.is_object());
            if (pbr.contains("baseColorFactor")) {
                RUNTIME_ASSERT(pbr["baseColorFactor"].size() == 4);
                for (uint64_t j = 0; j < 4; ++j) {
                    material_desc.base_color_factor[j] = pbr["baseColorFactor"][j];
                }
            }
            parse_tex_info(pbr, "baseColorTexture", context,
                material_desc.base_color_texture_index,
                material_desc.base_color_texcoord_index,
                material_desc.base_color_texture_sampler_index
            );
            parse_tex_info(pbr, "metallicRoughnessTexture", context,
                material_desc.metallic_roughness_texture_index,
                material_desc.metallic_roughness_texcoord_index,
                material_desc.metallic_roughness_texture_sampler_index
            );
            if (pbr.contains("metallicFactor")) {
                RUNTIME_ASSERT(pbr["metallicFactor"].is_number());
                material_desc.metallic_factor = pbr["metallicFactor"];
            }
            if (pbr.contains("roughnessFactor")) {
                RUNTIME_ASSERT(pbr["roughnessFactor"].is_number());
                material_desc.roughness_factor = pbr["roughnessFactor"];
            }
        }
        parse_tex_info(material, "normalTexture", context,
            material_desc.normal_texture_index,
            material_desc.normal_texcoord_index,
            material_desc.normal_texture_sampler_index
        );
        parse_tex_info(material, "occlusionTexture", context,
            material_desc.occlusion_texture_index,
            material_desc.occlusion_texcoord_index,
            material_desc.occlusion_texture_sampler_index
        );
        parse_tex_info(material, "emissiveTexture", context,
            material_desc.emissive_texture_index,
            material_desc.emissive_texcoord_index,
            material_desc.emissive_texture_sampler_index
        );
        if (material.contains("emissiveFactor")) {
            RUNTIME_ASSERT(material["emissiveFactor"].is_array() && material["emissiveFactor"].size() == 3);
            for (uint64_t j = 0; j < 3; ++j) {
                RUNTIME_ASSERT(material["emissiveFactor"][j].is_number());
                material_desc.emissive_factor[j] = material["emissiveFactor"][j];
            }
        }
        if (material.contains("alphaMode")) {
            RUNTIME_ASSERT(material["alphaMode"].is_string());
            const std::string& alpha_mode = material["alphaMode"];
            if (alpha_mode == "OPAQUE") material_desc.alpha_mode = static_cast<uint32_t>(AlphaMode::A_OPAQUE);
            else if (alpha_mode == "MASK") material_desc.alpha_mode = static_cast<uint32_t>(AlphaMode::A_MASK);
            else if (alpha_mode == "BLEND") material_desc.alpha_mode = static_cast<uint32_t>(AlphaMode::A_BLEND);
        }
        if (material.contains("doubleSided")) {
            RUNTIME_ASSERT(material["doubleSided"].is_boolean());
            material_desc.double_sided = material["doubleSided"];
        }
    }
}