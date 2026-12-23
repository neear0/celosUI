add_executable(celosui_checks checks.cpp)
target_link_libraries(celosui_checks PRIVATE celosui::celosui)
if(WIN32)
    target_compile_definitions(celosui_checks PRIVATE UNICODE _UNICODE)
endif()

add_test(NAME checks COMMAND celosui_checks)
