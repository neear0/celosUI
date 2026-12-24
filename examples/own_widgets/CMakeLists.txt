add_executable(celos_own main.cpp own.cpp)
target_link_libraries(celos_own PRIVATE celosui::celosui)
set_target_properties(celos_own PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/celos_own

if(WIN32)
    target_compile_definitions(celos_own PRIVATE UNICODE _UNICODE)
endif()
if(MSVC)
    target_link_options(celos_own PRIVATE $<$<NOT:$<CONFIG:Debug>>:/DEPENDENTLOADFLAG:0x800>) # see examples/demo/CMakeLists.txt
endif()

# the test is a program of its own with the same window. ctest runs it
if(CELOSUI_BUILD_TESTS)
    add_executable(celos_own_test test.cpp own.cpp)
    target_link_libraries(celos_own_test PRIVATE celosui::celosui)
    if(WIN32)
        target_compile_definitions(celos_own_test PRIVATE UNICODE _UNICODE)
    endif()
    add_test(NAME own_widgets COMMAND celos_own_test)
endif()
