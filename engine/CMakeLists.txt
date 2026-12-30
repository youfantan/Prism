cmake_minimum_required(VERSION 4.3)
project(Prism CXX)

set(CMAKE_CXX_STANDARD 20)

find_package(Freetype REQUIRED)
find_package(libjpeg-turbo CONFIG REQUIRED)
find_package(PNG REQUIRED)
find_package(directxtex CONFIG REQUIRED)

add_executable(engine-demo demo/engine_demo.cpp
        include/render/framework.h
        include/render/queue.h
        include/render/resource.h
        include/base.h
        include/utils.h
        include/io/font.h
        include/io/image.h
        src/render/framework.cpp
        include/microtrace.h
        include/render/sync.h
        include/parallel/threads.h
        include/render/render_graph.h
        include/render/graphics_pipeline.h
        include/render/context.h
        include/io/ram_alloc.h
        include/io/gram_alloc.h
        include/unicmd/unicmds.h
        include/types.h
        src/unicmd/graphics_cmd_list.cpp
        include/io/buffer.h
        include/unicmd/graphics_cmd_transpiler_d3d12.h
        include/unicmd/graphics_cmd_list.h
        include/unicmd/copy_cmd_list.h
        include/unicmd/copy_cmd_transpiler_d3d12.h
        src/unicmd/copy_cmd_list.cpp
        include/unicmd/unicmd_types_transpiler_d3d12.h
        include/io/model.h
        include/render/camera.h
        src/render/camera.cpp
        src/render/context.cpp
        src/render/descriptor.cpp
        src/render/queue.cpp
        src/render/resource.cpp
        include/render/resident.h
        src/render/render_graph.cpp
        src/render/resident.cpp
        src/render/sync.cpp
        src/io/model.cpp
        include/render/bootstrap.h
        include/render/compute_pipeline.h
        include/render/pipeline.h
        include/unicmd/compute_cmd_list.h
        include/unicmd/compute_cmd_transpiler_d3d12.h
        src/unicmd/compute_cmd_list.cpp
        include/io/cubemap.h
        include/render/descriptor.h
)

add_executable(prism-tools-glb2pm src/tools/glb_to_pm.cpp src/io/image.cpp
)
add_executable(prism-tools-ftsampler src/tools/font_sampler.cpp
        src/tools/env_bakery.cpp)
target_compile_definitions(engine-demo PRIVATE UNICODE NOMINMAX)
target_compile_definitions(prism-tools-glb2pm PRIVATE UNICODE NOMINMAX)
if (MSVC)
    target_compile_options(engine-demo PRIVATE /Zc:preprocessor)
    target_compile_options(prism-tools-glb2pm PRIVATE /Zc:preprocessor)
endif()
target_link_libraries(engine-demo PRIVATE Freetype::Freetype d3d12 dxgi dxguid bcrypt)
target_link_libraries(prism-tools-glb2pm PRIVATE Microsoft::DirectXTex libjpeg-turbo::turbojpeg PNG::PNG d3d11)
target_link_libraries(prism-tools-ftsampler PRIVATE Microsoft::DirectXTex Freetype::Freetype)