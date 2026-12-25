# Product targets, shared by the repository and the release package.
# Inputs: DXC_EXECUTABLE (found if unset), SSS_SHADER_OUT (default <build>/shaders).
get_filename_component(SSS_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
if(NOT SSS_SHADER_OUT)
    set(SSS_SHADER_OUT ${CMAKE_BINARY_DIR}/shaders)
endif()
if(NOT DXC_EXECUTABLE)
    find_program(DXC_EXECUTABLE dxc HINTS "$ENV{VULKAN_SDK}/Bin" REQUIRED)
endif()
file(MAKE_DIRECTORY ${SSS_SHADER_OUT})

file(READ ${CMAKE_CURRENT_LIST_DIR}/compile_manifest.json manifest)
string(JSON source GET "${manifest}" source)
string(JSON count LENGTH "${manifest}" shaders)
math(EXPR last "${count} - 1")
set(sss_csos)
foreach(i RANGE ${last})
    string(JSON output GET "${manifest}" shaders ${i} output)
    string(JSON profile GET "${manifest}" shaders ${i} profile)
    string(JSON ndefines LENGTH "${manifest}" shaders ${i} defines)
    math(EXPR lastdefine "${ndefines} - 1")
    set(defines)
    foreach(j RANGE ${lastdefine})
        string(JSON d GET "${manifest}" shaders ${i} defines ${j})
        list(APPEND defines -D ${d})
    endforeach()
    add_custom_command(OUTPUT ${SSS_SHADER_OUT}/${output}
        COMMAND ${DXC_EXECUTABLE} -nologo -T ${profile} -E main -WX -O3 ${defines} -Fo ${SSS_SHADER_OUT}/${output} ${SSS_ROOT}/${source}
        DEPENDS ${SSS_ROOT}/${source} ${CMAKE_CURRENT_LIST_DIR}/compile_manifest.json
        COMMENT "DXC ${output}"
        VERBATIM)
    list(APPEND sss_csos ${SSS_SHADER_OUT}/${output})
endforeach()
add_custom_target(sss_shaders ALL DEPENDS ${sss_csos})

add_library(sss_host STATIC ${SSS_ROOT}/host/src/screen_space_shadows.cpp ${SSS_ROOT}/host/src/parallel.cpp)
target_include_directories(sss_host PUBLIC ${SSS_ROOT}/host/include)
target_compile_features(sss_host PUBLIC cxx_std_20)
target_compile_options(sss_host PRIVATE /W4 /WX /permissive- /utf-8)

add_executable(sss_example ${SSS_ROOT}/examples/minimal/main.cpp)
target_compile_options(sss_example PRIVATE /W4 /WX /permissive- /utf-8)
target_link_libraries(sss_example PRIVATE sss_host d3d12 dxgi)
add_dependencies(sss_example sss_shaders)

add_executable(sss_selection_test ${SSS_ROOT}/tests/selection_test.cpp)
target_compile_options(sss_selection_test PRIVATE /W4 /WX /permissive- /utf-8)
target_link_libraries(sss_selection_test PRIVATE sss_host)
