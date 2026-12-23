# writes a file as c++: `const unsigned char* const <name>` with its bytes and `const int <name>_size`
#   celosui_write_embedded(<output.cpp> <file> <name> <c++ before the arrays> [<how to call the file in the comment>])
# also a script, celosui_embed_font() runs it at build time: cmake -DFILE= -DNAME= -DOUTPUT= -DHEADER= -P embed_file.cmake
function(celosui_write_embedded output file name before)
    file(SIZE ${file} size)
    file(READ ${file} hex HEX)
    math(EXPR missing "(8 - ${size} % 8) % 8")
    string(REPEAT "00" ${missing} padding)
    # eight bytes to a number, the first one the lowest. that's less than half of what single bytes take to write and to compile
    string(REGEX REPLACE "(..)(..)(..)(..)(..)(..)(..)(..)" "0x\\8\\7\\6\\5\\4\\3\\2\\1," numbers "${hex}${padding}")
    string(REPEAT "0x................," 8 row)
    string(REGEX REPLACE "(${row})" "\\1\n    " numbers "${numbers}")
    string(STRIP "${numbers}" numbers)
    file(WRITE ${output} "// ${ARGN}\n\n${before}\nstatic const uint64_t bytes[] = {\n    ${numbers}\n};\nconst unsigned char* const ${name} = (const unsigned char*)bytes;\nconst int ${name}_size = ${size};\n")
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
    get_filename_component(file_name ${FILE} NAME)
    celosui_write_embedded(${OUTPUT} ${FILE} celosia::resources::font_data::${NAME} "#include \"${HEADER}\"\n" "${file_name}, written by celosui_embed_font()")
endif()
