# writes the files in font_data/ and the shader gallery's image_data.cpp from the files in assets/, so the ui never parses font or image files from disk at runtime
# rerun after changing one: cmake -P ui/resources/embed_resources.cmake
# they're in the repository because the visual studio project can't run cmake. an app's own fonts are embedded as it's built, see cmake/celosui_embed_font.cmake
include(${CMAKE_CURRENT_LIST_DIR}/../../cmake/embed_file.cmake)
set(root ${CMAKE_CURRENT_LIST_DIR}/../..)

# one file per font, an app only links the ones it uses
foreach(font
    poppins_regular=Poppins-Regular.ttf
    poppins_italic=Poppins-Italic.ttf
    poppins_bold=Poppins-Bold.ttf
    jetbrains_mono=JetBrainsMono-Regular.ttf
    noto_sans=NotoSans-subset.ttf
    noto_math=NotoSansMath-subset.ttf
    noto_symbols=NotoSansSymbols2-subset.ttf
    noto_emoji=NotoEmoji-subset.ttf
)
    string(REPLACE "=" ";" font ${font})
    list(GET font 0 name)
    list(GET font 1 file)
    celosui_write_embedded(${root}/ui/resources/font_data/${name}.cpp ${root}/assets/${file} celosia::resources::font_data::${name}
        "#include \"../../ui.h\"\n" "assets/${file}, written by ui/resources/embed_resources.cmake, don't edit by hand")
endforeach()
celosui_write_embedded(${root}/examples/shaders/image_data.cpp ${root}/assets/images/test.png gallery::image_data::test
    "#include \"gallery.h\"\n" "assets/images/test.png, written by ui/resources/embed_resources.cmake, don't edit by hand")

# what the demo shows of its shaders, as text
set(shader_text "// the shaders in examples/demo/shaders, written by ui/resources/embed_resources.cmake, don't edit by hand\n\n#include \"shader_text.h\"\n")
foreach(shader cells dusk fire foil hole horizon rain silk)
    file(READ ${root}/examples/demo/shaders/${shader}.hlsl text)
    string(REPLACE "\r" "" text "${text}")
    string(APPEND shader_text "\nconst std::string_view demo::shader_text::${shader} = R\"~(${text})~\";\n")
endforeach()
file(WRITE ${root}/examples/demo/shader_text.cpp "${shader_text}")
