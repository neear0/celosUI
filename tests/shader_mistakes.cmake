# run by ctest with SCRIPT, cmake/shader_parameters.cmake, and a FOLDER to write into: what it says about mistakes in a shader

set(broken 0)
function(says where line text shader) # the file and line it's in, and a part of the message
    file(WRITE ${FOLDER}/wrong.hlsl "${shader}")
    execute_process(COMMAND ${CMAKE_COMMAND} -DSOURCE=${FOLDER}/wrong.hlsl -DSTRUCT=${FOLDER}/wrong.h -DMAIN=${FOLDER}/wrong_main.hlsl -P ${SCRIPT}
        RESULT_VARIABLE result ERROR_VARIABLE printed OUTPUT_QUIET)
    string(FIND "${printed}" "${text}" found)
    if(result EQUAL 0 OR found EQUAL -1 OR NOT printed MATCHES "/${where}[:(]${line}[:)]")
        message(NOTICE "broken: line ${line} of ${where} should say \"${text}\", it's:\n${printed}")
        math(EXPR broken "${broken} + 1")
        set(broken ${broken} PARENT_SCOPE)
    endif()
endfunction()

set(main "float4 effect_main(float2 uv, float2 pixel) { return 1.0; }\n")
says(wrong.hlsl 1 "there's no float4 effect_main" "float4 main(float2 uv) { return 1.0; }\n")
says(wrong.hlsl 3 "b can't be a colour, the types are float" "parameter(float, a, 1.0)\n\nparameter(colour, b, accent)\n${main}")
says(wrong.hlsl 2 "can't read \"parameter(float, speed)\", a parameter is parameter(type, name, default)" "\nparameter(float, speed)\n${main}")
says(wrong.hlsl 1 "tint can't be \"red\", a color is float4(red, green, blue, alpha) or one of the theme's" "parameter(color, tint, red)\n${main}")
says(wrong.hlsl 2 "time is something every shader has" "// the time\nparameter(float, time, 1.0)\n${main}")
says(wrong.hlsl 5 "there's a parameter called a already" "parameter(float, a, 1.0)\n/* two\nlines */\n\nparameter(int, a, 1)\n${main}")
says(wrong.hlsl 1 "it's parameter(image, photo, none)" "parameter(image, photo, test)\n${main}")
says(wrong.hlsl 1 "it's parameter(pixels, outside, 12)" "parameter(float, outside, 12)\n${main}")
says(wrong.hlsl 1 "a shader can have two pictures" "parameter(image, a, none)\nparameter(image, b, none)\nparameter(image, c, none)\n${main}")

file(WRITE ${FOLDER}/parts/a.hlsli "// a\n#include \"b.hlsli\"\n")
file(WRITE ${FOLDER}/parts/b.hlsli "\n\nparameter(float2, b)\n")
says(parts/a.hlsli 2 "so this one is \"parts/b.hlsli\"" "#include \"parts/a.hlsli\"\n${main}")
says(parts/b.hlsli 3 "can't read \"parameter(float2, b)\"" "#include \"parts/b.hlsli\"\n${main}")
if(broken)
    message(FATAL_ERROR "${broken} broken")
endif()
