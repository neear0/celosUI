# compiles a shader at build time into a header holding it as an array, <array> in shaders/<array>.h:
# dxbc for d3d11 (fxc) on win32, spir-v for vulkan (glslangValidator) on glfw
#   celosui_compile_shader(<name> <source> vertex|pixel <variable for the header's path> <variable for the array's name>
#                          [INCLUDES <directories>...] [DEPENDS <files it includes>...] [COMMAND_VARIABLE <variable>])
# COMMAND_VARIABLE gets the command that compiles <output>.hlsl to a file instead, for reloading: the output is @output@ in it
function(celosui_compile_shader name source stage header_variable array_variable)
    cmake_parse_arguments(PARSE_ARGV 5 arg "" "COMMAND_VARIABLE" "INCLUDES;DEPENDS")
    get_filename_component(source ${source} ABSOLUTE)
    get_filename_component(library_shaders ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../ui/shaders ABSOLUTE) # effect.hlsli
    set(output_dir ${CMAKE_CURRENT_BINARY_DIR}/shaders)
    set(includes)
    if(CELOSUI_PLATFORM STREQUAL "win32")
        string(SUBSTRING ${stage} 0 1 letter)
        foreach(directory ${arg_INCLUDES} ${library_shaders})
            file(TO_NATIVE_PATH ${directory} directory)
            list(APPEND includes /I ${directory})
        endforeach()
        set(array ${name}_dxbc)
        set(output ${output_dir}/${array}.h)
        set(compile ${CELOSUI_FXC} /nologo /T ${letter}s_4_0 /E main ${includes})
        set(command ${compile} /Fh ${output} /Vn ${array} ${source})
        set(reload ${compile} /Fo @output@ @output@.hlsl)
    else()
        if(stage STREQUAL "vertex")
            set(glslang_stage vert)
        else()
            set(glslang_stage frag)
        endif()
        foreach(directory ${arg_INCLUDES} ${library_shaders})
            list(APPEND includes -I${directory})
        endforeach()
        # -D: the source is hlsl, --auto-sampled-textures: texture + sampler pairs become the combined image samplers the renderer binds
        set(array ${name}_spirv)
        set(output ${output_dir}/${array}.h)
        set(compile ${CELOSUI_GLSLANG} -D -V -S ${glslang_stage} -e main ${includes} --auto-sampled-textures)
        set(command ${compile} --vn ${array} -o ${output} ${source})
        set(reload ${compile} -o @output@ @output@.hlsl)
    endif()
    add_custom_command(OUTPUT ${output}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${output_dir}
        COMMAND ${command}
        DEPENDS ${source} ${arg_DEPENDS}
        COMMENT "Compiling shader ${name}"
        VERBATIM
    )
    set(${header_variable} ${output} PARENT_SCOPE)
    set(${array_variable} ${array} PARENT_SCOPE)
    if(arg_COMMAND_VARIABLE)
        list(TRANSFORM reload PREPEND "\"")
        list(TRANSFORM reload APPEND "\"")
        list(JOIN reload " " reload)
        set(${arg_COMMAND_VARIABLE} "${reload}" PARENT_SCOPE)
    endif()
endfunction()

# adds shaders to a target: compiles each, embeds it, registers it and makes a c++ struct of its parameters. what it includes is
# found by itself.
#   celosui_add_shader(<target> <file.hlsl>...)
#
# aurora.hlsl has an effect_main() that says what color a pixel is, and its parameters:
#   parameter(color, tint, accent)
#   parameter(float, speed, 0.5)
#   float4 effect_main(float2 uv, float2 pixel) { ... }
# and c++ gets it from #include <shaders/aurora.h>:
#   effects::draw(core::drawlist(), min, max, shaders::aurora{ .speed = 2.f });
#
# the types are float, float2, float4, int, bool, color (a default can be one of the theme's: accent, accent_end, background,
# panel, text, or own, what a widget has without the shader), pixels (a size at scale 1, the shader gets it as big as the display
# needs it) and image (a picture, its default is none). one that's called outside is how far past its shape the shader draws. see
# README.md for what else a shader has.
#
# OWN_MAIN is for one that brings its own main() and draws with effects::t_constants, like the ones in ui/shaders/. it's
# effects::shaders::<file name>. with BACKDROP it reads what's drawn under it, and DEPENDS lists what it includes. in a static
# library nothing uses its registration by itself, the linker leaves it out unless effects::shaders::<file name> is used
function(celosui_add_shader target source)
    cmake_parse_arguments(PARSE_ARGV 2 arg "BACKDROP;OWN_MAIN" "" "DEPENDS")
    if(arg_UNPARSED_ARGUMENTS) # the others
        set(options ${ARGN})
        list(REMOVE_ITEM options ${arg_UNPARSED_ARGUMENTS})
        celosui_add_shader(${target} ${arg_UNPARSED_ARGUMENTS} ${options})
    endif()
    get_filename_component(source ${source} ABSOLUTE)
    get_filename_component(name ${source} NAME_WE)
    get_filename_component(source_dir ${source} DIRECTORY)
    get_filename_component(library ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.. ABSOLUTE)
    string(MAKE_C_IDENTIFIER ${name} identifier)
    if(NOT name STREQUAL identifier)
        message(FATAL_ERROR "celosui_add_shader: ${source} is called shaders::${name} in c++, so the file's name has to be a c++ name")
    endif()
    if(arg_BACKDROP AND NOT arg_OWN_MAIN)
        message(FATAL_ERROR "celosui_add_shader: BACKDROP is for OWN_MAIN, a shader with an effect_main() only has to use behind()")
    endif()
    set(depends)
    foreach(file ${arg_DEPENDS})
        get_filename_component(file ${file} ABSOLUTE)
        list(APPEND depends ${file})
    endforeach()

    set(compiled ${source})
    if(NOT arg_OWN_MAIN)
        set(generated_dir ${CMAKE_CURRENT_BINARY_DIR}/celosui_shaders) # what an app includes from
        set(struct ${generated_dir}/shaders/${name}.h)
        set(compiled ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}_main.hlsl)
        add_custom_command(OUTPUT ${compiled} BYPRODUCTS ${struct} # which is only written when it's different, so what includes it isn't compiled again for nothing
            COMMAND ${CMAKE_COMMAND} -DSOURCE=${source} -DSTRUCT=${struct} -DMAIN=${compiled} -DDEPFILE=${compiled}.d -P ${library}/cmake/shader_parameters.cmake
            DEPENDS ${source} ${library}/cmake/shader_parameters.cmake
            DEPFILE ${compiled}.d
            COMMENT "Reading the parameters of shader ${name}"
            VERBATIM
        )
        target_sources(${target} PRIVATE ${struct})
        target_include_directories(${target} PUBLIC ${generated_dir})
    endif()

    celosui_compile_shader(${name} ${compiled} pixel header array INCLUDES ${source_dir} COMMAND_VARIABLE reload
        DEPENDS ${depends} ${library}/ui/shaders/effect.hlsli ${library}/ui/shaders/effect_main.hlsli)

    if(arg_OWN_MAIN)
        set(files "watched")
        set(watched "static const char* const watched[] = { R\"~(${source})~\"")
        foreach(file ${depends})
            string(APPEND watched ", R\"~(${file})~\"")
        endforeach()
        string(APPEND watched " };")
        set(includes "")
        set(declaration "namespace celosia::effects::shaders { extern const t_shader ${name}; }")
        set(object "celosia::effects::shaders::${name}")
        if(arg_BACKDROP)
            set(traits "celosia::effects::uses_backdrop")
        else()
            set(traits "0")
        endif()
        set(make "nullptr")
        set(parameters "{}")
    else()
        set(files "celosia::shaders::${name}::files")
        set(watched "")
        set(includes "#include \"${struct}\"")
        set(declaration "")
        set(object "celosia::shaders::${name}::shader")
        set(traits "celosia::shaders::${name}::uses")
        set(make "[]() -> celosia::effects::t_fill { return celosia::shaders::${name}{}; }")
        set(parameters "celosia::shaders::${name}::parameters()")
    endif()
    set(registration ${CMAKE_CURRENT_BINARY_DIR}/shaders/${name}.cpp)
    file(CONFIGURE OUTPUT ${registration} CONTENT [[// generated by celosui_add_shader()
#include "@library@/ui/ui.h"
#ifdef _WIN32
#include <windows.h>
#endif
@includes@
#include "@header@"

#ifdef CELOSUI_SHADER_RELOAD
@watched@
static const celosia::effects::t_reload reload = { @files@, celosia::count(@files@), R"~(@reload@)~", R"~(@CMAKE_CURRENT_BINARY_DIR@/shaders/@name@.reload)~" };
#define RELOAD &reload
#else
#define RELOAD nullptr
#endif

@declaration@
const celosia::effects::t_shader @object@("@name@", @array@, sizeof(@array@), @traits@, @make@, RELOAD, @parameters@);
]] @ONLY)
    target_sources(${target} PRIVATE ${registration} ${header})
endfunction()
