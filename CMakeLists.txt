cmake_minimum_required(VERSION 3.25)
project(sss_research LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(sss_harness src/main.cpp src/parallel_glue.cpp src/host_glue.cpp host/src/parallel.cpp host/src/screen_space_shadows.cpp)
# Upstream's header defines BuildDispatchList out of line; main.cpp already has the original name.
set_source_files_properties(host/src/screen_space_shadows.cpp TARGET_DIRECTORY sss_harness PROPERTIES COMPILE_DEFINITIONS BuildDispatchList=BuildDispatchListForHost)
target_include_directories(sss_harness PRIVATE host/include)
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
add_kernel(owner_clear owner_clear.hlsl)
add_kernel(resolve far_trace.hlsl DET=1 FAR=0 HIZ=0)
foreach(t lin hiz)
    if(t STREQUAL "hiz")
        set(h 1)
    else()
        set(h 0)
    endif()
    add_kernel(far_${t}_det   far_trace.hlsl HIZ=${h} DET=1)
    add_kernel(far_${t}_skip  far_trace.hlsl HIZ=${h} DET=1 SKIP0=1)
    add_kernel(far_${t}_half  far_trace.hlsl HIZ=${h} DET=1 SKIP0=1 HALF=1)
    add_kernel(far_${t}_comp  far_trace.hlsl HIZ=${h} DET=1 SKIP0=1 HALF=2)
    add_kernel(far_${t}_compn far_trace.hlsl HIZ=${h} DET=1 SKIP0=1 HALF=2 FALLBACK=0)
endforeach()
add_kernel(temporal_reproj temporal.hlsl CLAMP=0)
add_kernel(temporal_clamp  temporal.hlsl CLAMP=1)

foreach(sc 16 32 60 64 96 128 192 256)
    add_kernel(orig_s${sc}  sss_main.hlsl SAMPLE_COUNT=${sc} UPSTREAM=1)
    add_kernel(ref32_s${sc} sss_main.hlsl SAMPLE_COUNT=${sc} UPSTREAM=1 REQUIRE_WAVE32=1)
    add_kernel(det_s${sc}     sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 DETERMINISTIC=1)
    add_kernel(detmm16_s${sc} sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 DETERMINISTIC=1 BLOCK_SIZE=16)
    add_kernel(owned_s${sc}     sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 OWNED=1)
    add_kernel(ownedmm16_s${sc} sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 OWNED=1 BLOCK_SIZE=16)
    add_kernel(recown_s${sc}    sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 OWNED=1 DIAG=2)
    add_kernel(recownneg_s${sc} sss_main.hlsl SAMPLE_COUNT=${sc} REQUIRE_WAVE32=1 OWNED=1 DIAG=2 OWNED_BREAK=1)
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

# Product (single-file shader, host API, example, selection test).
include(release/product.cmake)

# Phase 7 tests: boundary short counts of the product shader and the matching writer-record controls.
set(P7_CSOS)
foreach(sc 12 13 63)
    add_custom_command(OUTPUT ${SHADER_OUT}/sss_s${sc}.cso
        COMMAND ${DXC_EXECUTABLE} -nologo -T cs_6_0 -E main -WX -O3 -D SSS_SAMPLE_COUNT=${sc} -Fo ${SHADER_OUT}/sss_s${sc}.cso ${CMAKE_SOURCE_DIR}/shaders/ScreenSpaceShadows.hlsl
        DEPENDS ${CMAKE_SOURCE_DIR}/shaders/ScreenSpaceShadows.hlsl
        COMMENT "DXC sss_s${sc}"
        VERBATIM)
    add_custom_command(OUTPUT ${SHADER_OUT}/rec0_s${sc}.cso
        COMMAND ${DXC_EXECUTABLE} -nologo -T cs_6_6 -E main -WX -O3 -D SAMPLE_COUNT=${sc} -D REQUIRE_WAVE32=1 -D DIAG=2 -Fo ${SHADER_OUT}/rec0_s${sc}.cso ${CMAKE_SOURCE_DIR}/shaders/sss_main.hlsl
        DEPENDS ${SHADER_DEPS}
        COMMENT "DXC rec0_s${sc}"
        VERBATIM)
    list(APPEND P7_CSOS ${SHADER_OUT}/sss_s${sc}.cso ${SHADER_OUT}/rec0_s${sc}.cso)
endforeach()
add_custom_target(phase7_test_shaders ALL DEPENDS ${P7_CSOS})
add_dependencies(sss_harness sss_shaders phase7_test_shaders)

# Phase 7.1: product-file variants and test wrappers.
function(add_product name source profile)
    set(defines)
    foreach(d IN LISTS ARGN)
        list(APPEND defines -D ${d})
    endforeach()
    add_custom_command(OUTPUT ${SHADER_OUT}/${name}.cso
        COMMAND ${DXC_EXECUTABLE} -nologo -T ${profile} -E main -WX -O3 ${defines} -Fo ${SHADER_OUT}/${name}.cso ${CMAKE_SOURCE_DIR}/${source}
        DEPENDS ${CMAKE_SOURCE_DIR}/shaders/ScreenSpaceShadows.hlsl ${CMAKE_SOURCE_DIR}/${source}
        COMMENT "DXC ${name}"
        VERBATIM)
    set(P71_CSOS ${P71_CSOS} ${SHADER_OUT}/${name}.cso PARENT_SCOPE)
endfunction()

set(P71_CSOS)
set(SSS shaders/ScreenSpaceShadows.hlsl)
set(WRITERS tests/shaders/writers.hlsl)
foreach(sc 16 32 60 63 127 128 255 256)
    set(base SSS_SAMPLE_COUNT=${sc})
    if(sc EQUAL 127 OR sc EQUAL 255)
        list(APPEND base SSS_TEST_COUNTS=1)
        add_product(sss_s${sc} ${SSS} cs_6_0 ${base})
    endif()
    if(sc EQUAL 63)
        add_product(recpar_s${sc} ${WRITERS} cs_6_0 ${base} SSS_PARALLEL=1)
    endif()
    add_product(par_s${sc} ${SSS} cs_6_0 ${base} SSS_PARALLEL=1)
    add_product(sown_s${sc} ${SSS} cs_6_0 ${base} SSS_OWNED=1)
    add_product(recsown_s${sc} ${WRITERS} cs_6_0 ${base} SSS_OWNED=1)
    add_product(jit_s${sc} ${SSS} cs_6_0 ${base} SSS_ENABLE_JITTER=1)
    if(NOT sc EQUAL 63)
        add_product(recpar_s${sc} ${WRITERS} cs_6_0 ${base} SSS_PARALLEL=1)
    endif()
    if(sc GREATER 100)
        if(sc EQUAL 127 OR sc EQUAL 255)
            add_product(sssmm16_s${sc} ${SSS} cs_6_6 ${base} SSS_USE_MINMAX=1)
        endif()
        add_product(parmm16_s${sc} ${SSS} cs_6_6 ${base} SSS_USE_MINMAX=1 SSS_PARALLEL=1)
        add_product(sownmm16_s${sc} ${SSS} cs_6_6 ${base} SSS_USE_MINMAX=1 SSS_OWNED=1)
        add_product(recsownmm16_s${sc} ${WRITERS} cs_6_6 ${base} SSS_USE_MINMAX=1 SSS_OWNED=1)
        add_product(recparmm16_s${sc} ${WRITERS} cs_6_6 ${base} SSS_USE_MINMAX=1 SSS_PARALLEL=1)
        add_product(jitmm16_s${sc} ${SSS} cs_6_6 ${base} SSS_USE_MINMAX=1 SSS_ENABLE_JITTER=1)
    endif()
endforeach()
add_product(recsss_s60 ${WRITERS} cs_6_0 SSS_SAMPLE_COUNT=60)
add_product(parjit_s128 ${SSS} cs_6_0 SSS_SAMPLE_COUNT=128 SSS_PARALLEL=1 SSS_ENABLE_JITTER=1)
add_product(parjitmm16_s128 ${SSS} cs_6_6 SSS_SAMPLE_COUNT=128 SSS_PARALLEL=1 SSS_ENABLE_JITTER=1 SSS_USE_MINMAX=1)
add_custom_target(phase71_shaders ALL DEPENDS ${P71_CSOS})
add_dependencies(sss_harness phase71_shaders)
