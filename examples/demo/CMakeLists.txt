add_executable(celos_ui main.cpp main_window.cpp sidebar.cpp image_data.cpp)
target_link_libraries(celos_ui PRIVATE celosui::celosui)
set_target_properties(celos_ui PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/celos_ui

if(WIN32)
    target_compile_definitions(celos_ui PRIVATE UNICODE _UNICODE)
endif()
if(MSVC)
    # imported dlls are only looked up in system32, never next to the executable
    target_link_options(celos_ui PRIVATE $<$<NOT:$<CONFIG:Debug>>:/DEPENDENTLOADFLAG:0x800>)
endif()
