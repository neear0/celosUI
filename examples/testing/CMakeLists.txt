add_executable(celos_signup main.cpp signup.cpp)
target_link_libraries(celos_signup PRIVATE celosui::celosui)
set_target_properties(celos_signup PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/celos_signup

if(WIN32)
    target_compile_definitions(celos_signup PRIVATE UNICODE _UNICODE)
endif()
if(MSVC)
    target_link_options(celos_signup PRIVATE $<$<NOT:$<CONFIG:Debug>>:/DEPENDENTLOADFLAG:0x800>) # see examples/demo/CMakeLists.txt
endif()

# the test is a program of its own with the same window. ctest runs it
if(CELOSUI_BUILD_TESTS)
    add_executable(celos_signup_test test.cpp signup.cpp)
    target_link_libraries(celos_signup_test PRIVATE celosui::celosui)
    if(WIN32)
        target_compile_definitions(celos_signup_test PRIVATE UNICODE _UNICODE)
    endif()
    add_test(NAME signup COMMAND celos_signup_test)
endif()
