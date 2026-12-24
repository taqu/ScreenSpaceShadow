cmake_minimum_required(VERSION 3.25)
project(sss_research LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(sss_harness src/main.cpp)
target_compile_options(sss_harness PRIVATE /W4 /WX /permissive- /utf-8)
target_link_libraries(sss_harness PRIVATE d3d12 dxgi)

find_program(DXC_EXECUTABLE dxc HINTS "$ENV{VULKAN_SDK}/Bin" REQUIRED)

set(SHADER_OUT ${CMAKE_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_OUT})
file(GLOB SHADER_DEPS ${CMAKE_SOURCE_DIR}/shaders/* ${CMAKE_SOURCE_DIR}/third_party/bend_sss/*.h)
set(CSOS)

function(add_kernel name source)
    set(out ${SHADER_OUT}/${name}.cso)
    set(defines)
    foreach(d IN LISTS ARGN)
        list(APPEND defines -D ${d})
    endforeach()
    add_custom_command(OUTPUT ${out}
        COMMAND ${DXC_EXECUTABLE} -nologo -T cs_6_6 -E main -WX -O3 ${defines} -Fo ${out} ${CMAKE_SOURCE_DIR}/shaders/${source}
        DEPENDS ${SHADER_DEPS}
        COMMENT "DXC ${name}"
        VERBATIM)
    set(CSOS ${CSOS} ${out} PARENT_SCOPE)
endfunction()

add_kernel(probe_default wave_probe.hlsl)
add_kernel(probe_wave32 wave_probe.hlsl REQUIRE_WAVE32=1)
add_kernel(pyramid  pyramid_build.hlsl)
add_kernel(far_lin  far_trace.hlsl HIZ=0)
add_kernel(far_hiz  far_trace.hlsl HIZ=1)
add_kernel(far_lind far_trace.hlsl HIZ=0 DIAG=1)
add_kernel(far_hizd far_trace.hlsl HIZ=1 DIAG=1)
add_kernel(temporal_reproj temporal.hlsl CLAMP=0)
add_kernel(temporal_clamp  temporal.hlsl CLAMP=1)

foreach(sc 16 32 60 64 128 256)
    add_kernel(orig_s${sc}  sss_main.hlsl SAMPLE_COUNT=${sc} UPSTREAM=1)
    add_kernel(ref32_s${sc} sss_main.hlsl SAMPLE_COUNT=${sc} UPSTREAM=1 REQUIRE_WAVE32=1)
    add_kernel(adapt_s${sc} sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 ADAPT=1)
    add_kernel(diag0_s${sc} sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 DIAG=1)
    add_kernel(rec0_s${sc}  sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 DIAG=2)
    foreach(b 4 8 16 32)
        add_kernel(mm${b}_s${sc}   sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 BLOCK_SIZE=${b})
        add_kernel(diag${b}_s${sc} sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 BLOCK_SIZE=${b} DIAG=1)
        add_kernel(rec${b}_s${sc}  sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 BLOCK_SIZE=${b} DIAG=2)
    endforeach()
    foreach(b 8 16 32)
        add_kernel(co${b}_s${sc} sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 BLOCK_SIZE=${b} COHERENT=1)
        add_kernel(diagco${b}_s${sc} sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 BLOCK_SIZE=${b} COHERENT=1 DIAG=1)
        add_kernel(recco${b}_s${sc} sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 BLOCK_SIZE=${b} COHERENT=1 DIAG=2)
    endforeach()
endforeach()

add_custom_target(shaders ALL DEPENDS ${CSOS})
add_dependencies(sss_harness shaders)

enable_testing()
add_test(NAME bounds_oracle COMMAND sss_harness selftest)
