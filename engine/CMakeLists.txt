cmake_minimum_required(VERSION 4.3)
project(Prism CXX)

set(CMAKE_CXX_STANDARD 20)

find_package(Freetype REQUIRED)
find_package(libjpeg-turbo CONFIG REQUIRED)
find_package(PNG REQUIRED)
find_package(directxtex CONFIG REQUIRED)

add_library(prism-engine STATIC
        include/base.h
        include/microtrace.h
        include/types.h
        include/utils.h
        include/io/buffer.h
        include/io/cubemap.h
        include/io/font.h
        include/io/gram_alloc.h
        include/io/image.h
        include/io/model.h
        include/io/ram_alloc.h
        include/parallel/threads.h
        include/render/bootstrap.h
        include/render/camera.h
        include/render/compute_pipeline.h
        include/render/context.h
        include/render/descriptor.h
        include/render/framework.h
        include/render/graphics_pipeline.h
        include/render/pipeline.h
        include/render/queue.h
        include/render/render_graph.h
        include/render/resident.h
        include/render/resource.h
        include/render/sync.h
        include/unicmd/compute_cmd_list.h
        include/unicmd/compute_cmd_transpiler_d3d12.h
        include/unicmd/copy_cmd_list.h
        include/unicmd/copy_cmd_transpiler_d3d12.h
        include/unicmd/graphics_cmd_list.h
        include/unicmd/graphics_cmd_transpiler_d3d12.h
        include/unicmd/unicmd_types_transpiler_d3d12.h
        include/unicmd/unicmds.h
        src/io/model.cpp
        src/render/camera.cpp
        src/render/context.cpp
        src/render/descriptor.cpp
        src/render/framework.cpp
        src/render/queue.cpp
        src/render/render_graph.cpp
        src/render/resident.cpp
        src/render/resource.cpp
        src/render/sync.cpp
        src/unicmd/compute_cmd_list.cpp
        src/unicmd/copy_cmd_list.cpp
        src/unicmd/graphics_cmd_list.cpp
)
target_compile_definitions(prism-engine PUBLIC UNICODE NOMINMAX)
if (MSVC)
    target_compile_options(prism-engine PUBLIC /Zc:preprocessor)
endif()
target_link_libraries(prism-engine PUBLIC d3d12 dxgi dxguid bcrypt)
add_executable(engine-demo-raytracing demo/engine_demo_raytracing.cpp)
target_link_libraries(engine-demo-raytracing PRIVATE prism-engine)
add_executable(engine-demo-pbr demo/engine_demo_pbr.cpp)
target_link_libraries(engine-demo-pbr PRIVATE prism-engine)
target_link_libraries(engine-demo-raytracing PRIVATE prism-engine)

add_executable(prism-tools-glb2pm src/tools/glb_to_pm.cpp src/io/image.cpp)
target_compile_definitions(prism-tools-glb2pm PRIVATE UNICODE NOMINMAX)
if (MSVC)
    target_compile_options(prism-engine PUBLIC /Zi)
    target_link_options(engine-demo-pbr PRIVATE /DEBUG /OPT:REF /OPT:ICF)
    target_link_options(engine-demo-raytracing PRIVATE /DEBUG /OPT:REF /OPT:ICF)
    target_compile_options(prism-tools-glb2pm PRIVATE /Zc:preprocessor /Zi)
endif()
target_link_libraries(prism-tools-glb2pm PRIVATE Microsoft::DirectXTex libjpeg-turbo::turbojpeg PNG::PNG d3d11)

add_executable(prism-tools-ftsampler src/tools/font_sampler.cpp)
target_link_libraries(prism-tools-ftsampler PRIVATE Microsoft::DirectXTex Freetype::Freetype)

add_executable(prism-tools-envbakery src/tools/env_bakery.cpp)
target_link_libraries(prism-tools-envbakery PRIVATE prism-engine Microsoft::DirectXTex d3d11)
