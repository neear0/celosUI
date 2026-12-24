add_executable(celos_windows main.cpp)
target_link_libraries(celos_windows PRIVATE celosui::celosui)
set_target_properties(celos_windows PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/celos_windows

if(WIN32)
    target_compile_definitions(celos_windows PRIVATE UNICODE _UNICODE)
endif()
if(MSVC)
    target_link_options(celos_windows PRIVATE $<$<NOT:$<CONFIG:Debug>>:/DEPENDENTLOADFLAG:0x800>) # see examples/demo/CMakeLists.txt
endif()
