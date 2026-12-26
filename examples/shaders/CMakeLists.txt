celosui_app(celos_shaders main.cpp gallery.cpp ../demo/image_data.cpp NAME "CelosUI shaders")
foreach(shader aurora dots lens neon relief ripple shine spotlight stripes)
    celosui_add_shader(celos_shaders shaders/${shader}.hlsl)
endforeach()
