add_executable(celos_custom main.cpp)
target_link_libraries(celos_custom PRIVATE celosui::celosui)
set_target_properties(celos_custom PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/celos_custom

if(WIN32)
    target_compile_definitions(celos_custom PRIVATE UNICODE _UNICODE)
endif()
if(MSVC)
    target_link_options(celos_custom PRIVATE $<$<NOT:$<CONFIG:Debug>>:/DEPENDENTLOADFLAG:0x800>) # see examples/demo/CMakeLists.txt
endif()
