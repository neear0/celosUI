add_executable(celosui_checks checks.cpp)
target_link_libraries(celosui_checks PRIVATE celosui::celosui)
celosui_embed_font(celosui_checks poppins_light ../assets/Poppins-Light.ttf)
foreach(shader probe moving swapped)
    celosui_add_shader(celosui_checks shaders/${shader}.hlsl)
endforeach()

# checks.cpp changes this one while it runs
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/edited.hlsl "parameter(color, tint, float4(1.0, 0.0, 0.0, 1.0))\nfloat4 effect_main(float2 uv, float2 pixel) { return tint; }\n")
celosui_add_shader(celosui_checks ${CMAKE_CURRENT_BINARY_DIR}/edited.hlsl)
target_compile_definitions(celosui_checks PRIVATE EDITED_SHADER="${CMAKE_CURRENT_BINARY_DIR}/edited.hlsl")
if(WIN32)
    target_compile_definitions(celosui_checks PRIVATE UNICODE _UNICODE)
endif()

add_test(NAME checks COMMAND celosui_checks)
