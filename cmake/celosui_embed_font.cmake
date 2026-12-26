# compiles a font into a target, ui files are never read while the app runs:
#   celosui_embed_font(<target> <name> <file.ttf or .otf>)
#
#   #include <celosui_fonts/<name>.h>
#   using namespace celosia::resources;
#   fonts::add("heading", { font_data::<name>, font_data::<name>_size, 20.f });
#   fonts::add_fallback(font_data::<name>, font_data::<name>_size);  // or for characters the other fonts don't have
function(celosui_embed_font target name file)
    get_filename_component(file ${file} ABSOLUTE)
    set(script ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/embed_file.cmake)
    set(output_dir ${CMAKE_CURRENT_BINARY_DIR}/celosui_fonts)
    set(header ${output_dir}/celosui_fonts/${name}.h)
    set(output ${output_dir}/${name}.cpp)
    file(CONFIGURE OUTPUT ${header} CONTENT "#pragma once
#include <cstdint>

namespace celosia::resources::font_data {
    extern const unsigned char* const ${name};
    extern const int ${name}_size;
}
")
    add_custom_command(OUTPUT ${output}
        COMMAND ${CMAKE_COMMAND} -DFILE=${file} -DNAME=celosia::resources::font_data::${name} -DOUTPUT=${output} -DHEADER=celosui_fonts/${name}.h -DBY=celosui_embed_font -P ${script}
        DEPENDS ${file} ${script}
        COMMENT "Embedding font ${name}"
        VERBATIM
    )
    target_sources(${target} PRIVATE ${output})
    set_source_files_properties(${output} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(${target} PRIVATE ${output_dir})
endfunction()
