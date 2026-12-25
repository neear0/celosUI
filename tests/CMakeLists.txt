add_executable(celosui_checks checks.cpp)
target_link_libraries(celosui_checks PRIVATE celosui::celosui)
celosui_embed_font(celosui_checks poppins_light ../assets/Poppins-Light.ttf)
celosui_embed_font(celosui_checks emoji fonts/emoji.ttf) # a few of Twemoji's (Copyright Twitter, Inc and other contributors, CC-BY 4.0)
foreach(shader probe moving slow shared swapped around halves multiplied plain)
    celosui_add_shader(celosui_checks shaders/${shader}.hlsl)
endforeach()

# checks.cpp changes these two while it runs
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/edited.hlsl "#include \"edited.hlsli\"\nparameter(color, tint, float4(1.0, 0.0, 0.0, 1.0))\nfloat4 effect_main(float2 uv, float2 pixel) { return seen(tint); }\n")
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/edited.hlsli "float4 seen(float4 color) { return color; }\n")
celosui_add_shader(celosui_checks ${CMAKE_CURRENT_BINARY_DIR}/edited.hlsl)
target_compile_definitions(celosui_checks PRIVATE EDITED_SHADER="${CMAKE_CURRENT_BINARY_DIR}/edited.hlsl")
if(WIN32)
    target_compile_definitions(celosui_checks PRIVATE UNICODE _UNICODE)
endif()

if("Arabic" IN_LIST CELOSUI_SCRIPTS AND "Hebrew" IN_LIST CELOSUI_SCRIPTS)
    target_compile_definitions(celosui_checks PRIVATE WITH_SCRIPTS)
endif()
if("Thai" IN_LIST CELOSUI_SCRIPTS AND "Lao" IN_LIST CELOSUI_SCRIPTS AND "Khmer" IN_LIST CELOSUI_SCRIPTS AND "Myanmar" IN_LIST CELOSUI_SCRIPTS)
    target_compile_definitions(celosui_checks PRIVATE WITH_WORDS)
endif()

set(misused "Validation Error") # vulkan's validation layers print it when they're on, see .github/workflows/build.yml
add_test(NAME checks COMMAND celosui_checks)
add_test(NAME checks_from_the_right COMMAND celosui_checks --from-the-right)
set_tests_properties(checks checks_from_the_right PROPERTIES FAIL_REGULAR_EXPRESSION ${misused} RESOURCE_LOCK checks) # they change the same files
add_test(NAME shader_mistakes COMMAND ${CMAKE_COMMAND} -DSCRIPT=${PROJECT_SOURCE_DIR}/cmake/shader_parameters.cmake -DFOLDER=${CMAKE_CURRENT_BINARY_DIR}/mistakes
    -P ${CMAKE_CURRENT_SOURCE_DIR}/shader_mistakes.cmake)

if(CELOSUI_WINDOW_TESTS)
    add_executable(celosui_window_checks window.cpp)
    target_link_libraries(celosui_window_checks PRIVATE celosui::celosui)
    if(WIN32)
        target_compile_definitions(celosui_window_checks PRIVATE UNICODE _UNICODE)
        target_link_libraries(celosui_window_checks PRIVATE dwmapi)
    else()
        target_link_libraries(celosui_window_checks PRIVATE X11::X11)
    endif()
    add_test(NAME window COMMAND celosui_window_checks)
    set_tests_properties(window PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120 FAIL_REGULAR_EXPRESSION ${misused})
endif()
