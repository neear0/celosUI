add_executable(celos_chat main.cpp chat.cpp conversation.cpp)
target_link_libraries(celos_chat PRIVATE celosui::celosui)
set_target_properties(celos_chat PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}) # build/celos_chat

if(WIN32)
    target_compile_definitions(celos_chat PRIVATE UNICODE _UNICODE)
endif()
if(MSVC)
    target_link_options(celos_chat PRIVATE $<$<NOT:$<CONFIG:Debug>>:/DEPENDENTLOADFLAG:0x800>) # see examples/demo/CMakeLists.txt
endif()

# the test is a program of its own with the same window. ctest runs it
if(CELOSUI_BUILD_TESTS)
    add_executable(celos_chat_test test.cpp chat.cpp conversation.cpp)
    target_link_libraries(celos_chat_test PRIVATE celosui::celosui)
    if(WIN32)
        target_compile_definitions(celos_chat_test PRIVATE UNICODE _UNICODE)
    endif()
    add_test(NAME chat_example COMMAND celos_chat_test)
endif()
