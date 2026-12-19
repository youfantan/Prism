cmake_minimum_required(VERSION 4.3)
project(Prism CXX)

set(CMAKE_CXX_STANDARD 20)

find_package(Freetype REQUIRED)
find_package(libjpeg-turbo CONFIG REQUIRED)
find_package(PNG REQUIRED)

add_executable(engine-demo demo/engine_demo.cpp
        include/render/framework.h
        include/render/command.h
        include/render/resource.h
        include/base.h
        include/utils.h
        include/io/font.h
        include/io/image.h
        src/render/framework.cpp
        include/microtrace.h
        include/render/sync.h
        include/parallel/threads.h
        include/graph/render_graph.h
        include/render/graphics_pipeline.h
        include/render/context.h
        include/io/alloc.h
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
        demo/glb_to_pm.cpp
)


target_compile_definitions(engine-demo PRIVATE UNICODE NOMINMAX)
if (MSVC)
    target_compile_options(engine-demo PRIVATE /Zc:preprocessor)
endif()
target_link_libraries(engine-demo PRIVATE Freetype::Freetype d3d12 dxgi dxguid bcrypt libjpeg-turbo::turbojpeg PNG::PNG)