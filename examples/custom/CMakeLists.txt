celosui_app(celos_custom main.cpp NAME "CelosUI with a look of its own")
celosui_add_shader(celos_custom ../shaders/shaders/aurora.hlsl ../shaders/shaders/dots.hlsl ../shaders/shaders/neon.hlsl ../shaders/shaders/spotlight.hlsl ../shaders/shaders/stripes.hlsl) # for amber.theme
target_compile_definitions(celos_custom PRIVATE CUSTOM_THEME="${CMAKE_CURRENT_SOURCE_DIR}/amber.theme")
