celosui_app(celos_custom main.cpp NAME "CelosUI with a look of its own")
target_compile_definitions(celos_custom PRIVATE CUSTOM_THEME="${CMAKE_CURRENT_SOURCE_DIR}/amber.theme")
