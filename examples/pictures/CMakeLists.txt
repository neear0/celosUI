add_executable(celos_pictures main.cpp viewer.cpp)
target_link_libraries(celos_pictures PRIVATE celosui::celosui)
set_target_properties(celos_pictures PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/celos_pictures

if(WIN32)
    target_compile_definitions(celos_pictures PRIVATE UNICODE _UNICODE)
endif()
if(MSVC)
    target_link_options(celos_pictures PRIVATE $<$<NOT:$<CONFIG:Debug>>:/DEPENDENTLOADFLAG:0x800>) # see examples/demo/CMakeLists.txt
endif()

# the test is a program of its own with the same window. ctest runs it
if(CELOSUI_BUILD_TESTS)
    add_executable(celos_pictures_test test.cpp viewer.cpp)
    target_link_libraries(celos_pictures_test PRIVATE celosui::celosui)
    if(WIN32)
        target_compile_definitions(celos_pictures_test PRIVATE UNICODE _UNICODE)
    endif()
    add_test(NAME pictures_example COMMAND celos_pictures_test)
endif()
