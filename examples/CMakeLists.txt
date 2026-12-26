# each of them is an app of its own, build/celos_ui and so on. the ones with a test have it next to them
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
set(BUILD_TESTING ${CELOSUI_BUILD_TESTS})
set(celosui_app_rules EXCLUDE_FROM_ALL) # only installed by their names: cmake --install build --component celos_chat --prefix ~/.local
foreach(example demo board chat custom markdown own_widgets pictures shaders table testing widgets windows)
    add_subdirectory(${example})
endforeach()
