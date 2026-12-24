# run while building by celosui_add_shader(): reads SOURCE's parameter() lines and writes the c++ struct of them (STRUCT) and
# the file that gets compiled (MAIN), which puts the parameters, the shader and the entry point together

cmake_minimum_required(VERSION 3.20)
get_filename_component(name ${SOURCE} NAME_WE)
get_filename_component(file_name ${SOURCE} NAME)

macro(read_code path variable) # without what cmake's lists would trip over
    file(READ "${path}" ${variable})
    string(REGEX REPLACE "[][;\\]" " " ${variable} "${${variable}}")
    string(REPLACE "\r" "" ${variable} "${${variable}}")
endmacro()
function(strip_comments variable)
    string(REGEX REPLACE "//[^\n]*" "" code "${${variable}}")
    string(REGEX REPLACE "/[*]([^*]|[*]+[^*/])*[*]+/" "" code "${code}")
    set(${variable} "${code}" PARENT_SCOPE)
endfunction()

read_code("${SOURCE}" text)
set(code "${text}")
strip_comments(code)
set(all "${code}")
foreach(file ${DEPENDS})
    read_code("${file}" included)
    strip_comments(included)
    string(APPEND all "\n${included}")
endforeach()
if(NOT code MATCHES "effect_main *[(]")
    message(FATAL_ERROR "${SOURCE}: there's no float4 effect_main(float2 uv, float2 pixel) in it")
endif()
string(REGEX REPLACE "parameter[ \t]*[(][^\n]*" "" body "${all}")

function(uses pattern out) # as a name of its own in the code
    if(" ${body} " MATCHES "[^A-Za-z0-9_.]${pattern}")
        set(${out} TRUE PARENT_SCOPE)
    else()
        set(${out} FALSE PARENT_SCOPE)
    endif()
endfunction()
uses("time[^A-Za-z0-9_]" uses_time)
uses("mouse[^A-Za-z0-9_]" uses_mouse)
uses("image[ \t]*[(]" uses_image)
uses("behind[ \t]*[(]" uses_behind)
if(uses_image AND uses_behind)
    message(FATAL_ERROR "${SOURCE}: a shader can use image() or behind(), not both, there's one texture")
endif()

set(taken size mouse time rounding hovered held scale from_edge image behind reach shader uses main write
    effect_rect source_texture source_sampler)
set(theme_colors accent accent_end background panel text)
set(floats 13) # those of effects::t_inputs come first
set(padding 0)
set(fields "")   # of the shader's constant buffer
set(members "")  # of the struct
set(writes "")
set(uses_outside FALSE)
string(REPLACE "\n" ";" lines "${text}")
foreach(line ${lines})
    if(NOT line MATCHES "^[ \t]*parameter[ \t]*[(]")
        continue()
    endif()
    if(NOT line MATCHES "^[ \t]*parameter[ \t]*[(][ \t]*([a-z0-9]+)[ \t]*,[ \t]*([A-Za-z_][A-Za-z0-9_]*)[ \t]*,[ \t]*(.*[^ \t])[ \t]*[)][ \t]*(//[^\n]*)?$")
        message(FATAL_ERROR "${SOURCE}: can't read \"${line}\", a parameter is parameter(type, name, default) on a line of its own")
    endif()
    set(type ${CMAKE_MATCH_1})
    set(parameter ${CMAKE_MATCH_2})
    set(value "${CMAKE_MATCH_3}")
    set(comment "${CMAKE_MATCH_4}")
    if(value MATCHES "^(.*[^ \t])[ \t]*[)][ \t]*(//.*)$") # a bracket in the comment
        set(value "${CMAKE_MATCH_1}")
        set(comment "${CMAKE_MATCH_2}")
    endif()
    if(parameter IN_LIST taken)
        message(FATAL_ERROR "${SOURCE}: ${parameter} is something every shader has, the parameter needs another name")
    endif()
    if(parameter STREQUAL "outside")
        if(NOT type STREQUAL "pixels")
            message(FATAL_ERROR "${SOURCE}: outside is how far past its shape the shader draws, so it's parameter(pixels, outside, ${value})")
        endif()
        set(uses_outside TRUE)
    endif()

    string(REGEX REPLACE "([0-9]+[.][0-9]*|[.][0-9]+)f?" "\\1f" cpp_value "${value}") # 0.5 is a double in c++
    set(shader_type ${type})
    set(count 1)
    set(written ${parameter})
    if(type STREQUAL "float" OR type STREQUAL "int" OR type STREQUAL "bool")
        set(cpp_type ${type})
    elseif(type STREQUAL "pixels")
        set(shader_type float)
        set(cpp_type float)
        set(written "effects::to_pixels(${parameter} * style::scale)")
    elseif(type STREQUAL "float2")
        set(count 2)
        set(cpp_type t_vec2)
        string(REPLACE "float2" "t_vec2" cpp_value "${cpp_value}")
    elseif(type STREQUAL "float4")
        set(count 4)
        set(cpp_type t_vec4)
        string(REPLACE "float4" "t_vec4" cpp_value "${cpp_value}")
    elseif(type STREQUAL "color")
        set(shader_type float4)
        set(count 4)
        set(cpp_type effects::t_tint)
        if(cpp_value IN_LIST theme_colors)
            set(cpp_value "effects::theme::${cpp_value}")
        elseif(cpp_value MATCHES "^float4[ \t]*[(]")
            string(REPLACE "float4" "t_vec4" cpp_value "${cpp_value}")
        else()
            message(FATAL_ERROR "${SOURCE}: ${parameter} can't be \"${value}\", a color is float4(red, green, blue, alpha) or one of the theme's: ${theme_colors}")
        endif()
    else()
        message(FATAL_ERROR "${SOURCE}: ${parameter} can't be a ${type}, the types are float, float2, float4, int, bool, color and pixels")
    endif()

    # where both compilers put it: a float2 on 8 bytes and a float4 on 16, with the gap written out
    math(EXPR gap "(${count} - ${floats} % ${count}) % ${count}")
    foreach(i RANGE 1 ${gap})
        if(gap GREATER 0)
            string(APPEND fields " float effect_gap${padding};")
            math(EXPR padding "${padding} + 1")
        endif()
    endforeach()
    math(EXPR floats "${floats} + ${gap}")
    string(APPEND fields " ${shader_type} ${parameter};")
    if(comment)
        set(comment " ${comment}")
    endif()
    string(APPEND members "        ${cpp_type} ${parameter} = ${cpp_value};${comment}\n")
    string(APPEND writes "            effects::put(out + ${floats}, ${written});\n")
    math(EXPR floats "${floats} + ${count}")
endforeach()
math(EXPR floats "(${floats} + 3) / 4 * 4")

set(traits "0")
set(defines "#define EFFECT_MAIN\n#define EFFECT_PARAMETERS${fields}\n")
if(uses_time)
    string(APPEND traits " | effects::uses_time")
endif()
if(uses_mouse)
    string(APPEND traits " | effects::uses_mouse")
endif()
if(uses_outside)
    string(APPEND defines "#define EFFECT_OUTSIDE\n")
endif()
if(uses_image)
    string(APPEND traits " | effects::uses_image")
    string(APPEND defines "#define EFFECT_IMAGE\n")
    string(APPEND members "        t_texture image = nullptr; // what image() reads, nothing is drawn without one\n")
endif()
if(uses_behind)
    string(APPEND traits " | effects::uses_backdrop")
    string(APPEND defines "#define EFFECT_BEHIND\n")
    string(APPEND members "        float reach = FLT_MAX; // how far past its edges it looks with behind(), in pixels at scale 1. the less the cheaper\n")
endif()
set(main "// generated from ${file_name} by celosui_add_shader()\n${defines}#include \"effect.hlsli\"\n#include \"${file_name}\"\n#include \"effect_main.hlsli\"\n")
file(WRITE "${MAIN}" "${main}")

file(CONFIGURE OUTPUT "${STRUCT}" CONTENT [=[// generated from @file_name@ by celosui_add_shader()
#pragma once
#include <ui/ui.h>

namespace celosia::shaders {
    struct @name@ { // draw it with effects::draw() or put it in one of style::fills
@members@
        static const effects::t_shader shader;
        static constexpr int uses = @traits@;
        static constexpr int floats = @floats@; // it takes in the shader's constant buffer
        static constexpr const char main[] = R"~(@main@)~";
        void write([[maybe_unused]] float* out) const { // where the shader has them
@writes@        }
    };
}
]=] @ONLY)
