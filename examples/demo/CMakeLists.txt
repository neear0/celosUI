celosui_app(celos_ui main.cpp main_window.cpp sidebar.cpp actions.cpp garden.cpp flower.cpp glow.cpp page_bloom.cpp page_sparks.cpp page_fireworks.cpp page_seeds.cpp
    page_shaders.cpp page_look.cpp shader_text.cpp NAME "Celosia UI" TEST test.cpp)
celosui_add_shader(celos_ui shaders/burn.hlsl shaders/cells.hlsl shaders/dusk.hlsl shaders/fire.hlsl shaders/foil.hlsl shaders/hole.hlsl shaders/horizon.hlsl
    shaders/rain.hlsl shaders/silk.hlsl shaders/wave.hlsl ../shaders/shaders/shine.hlsl)
