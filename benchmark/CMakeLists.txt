add_executable(celosui_benchmark main.cpp allocations.cpp ../examples/demo/main_window.cpp ../examples/demo/sidebar.cpp ../examples/demo/image_data.cpp ../examples/shaders/gallery.cpp)
target_link_libraries(celosui_benchmark PRIVATE celosui::celosui)
foreach(shader aurora dots lens neon relief ripple shine spotlight stripes)
    celosui_add_shader(celosui_benchmark ../examples/shaders/shaders/${shader}.hlsl)
endforeach()
set_target_properties(celosui_benchmark PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/celosui_benchmark
if(WIN32)
    target_compile_definitions(celosui_benchmark PRIVATE UNICODE _UNICODE)
endif()

add_test(NAME benchmark_limits COMMAND celosui_benchmark --frames 10 --check ${CMAKE_CURRENT_SOURCE_DIR}/limits.txt CONFIGURATIONS Release) # debug builds allocate for their own checks
