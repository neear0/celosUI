add_executable(celos_markdown main.cpp)
target_link_libraries(celos_markdown PRIVATE celosui::celosui)
set_target_properties(celos_markdown PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/celos_markdown

if(WIN32)
    target_compile_definitions(celos_markdown PRIVATE UNICODE _UNICODE)
endif()
if(MSVC)
    target_link_options(celos_markdown PRIVATE $<$<NOT:$<CONFIG:Debug>>:/DEPENDENTLOADFLAG:0x800>) # see examples/demo/CMakeLists.txt
endif()
