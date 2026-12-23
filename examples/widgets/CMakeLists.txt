add_executable(celos_widgets main.cpp)
target_link_libraries(celos_widgets PRIVATE celosui::celosui)
set_target_properties(celos_widgets PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/celos_widgets

if(WIN32)
    target_compile_definitions(celos_widgets PRIVATE UNICODE _UNICODE)
endif()
if(MSVC)
    target_link_options(celos_widgets PRIVATE $<$<NOT:$<CONFIG:Debug>>:/DEPENDENTLOADFLAG:0x800>) # see examples/demo/CMakeLists.txt
endif()
