add_executable(celos_shaders main.cpp gallery.cpp ../demo/image_data.cpp)
target_link_libraries(celos_shaders PRIVATE celosui::celosui)
foreach(shader aurora dots lens neon relief ripple shine spotlight stripes)
    celosui_add_shader(celos_shaders shaders/${shader}.hlsl)
endforeach()
set_target_properties(celos_shaders PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/celos_shaders

if(WIN32)
    target_compile_definitions(celos_shaders PRIVATE UNICODE _UNICODE)
endif()
if(MSVC)
    target_link_options(celos_shaders PRIVATE $<$<NOT:$<CONFIG:Debug>>:/DEPENDENTLOADFLAG:0x800>) # see examples/demo/CMakeLists.txt
endif()
