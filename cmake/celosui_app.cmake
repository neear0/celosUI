# an app: a program with CelosUI in it, and what the system shows of it
#   celosui_app(<target> <sources>...
#       [NAME "My notes"]          what people read. without one it's the target's name, like the ID
#       [ID com.example.notes]     which app it is, for the system. it stays the same in all versions
#       [VERSION 1.2.0]            the project's without one
#       [ICON icon.png]            256 x 256 is enough for windows and 512 x 512 for linux, the smaller sizes are made out of it
#       [ABOUT "..."]              what it's for, in a line
#       [PUBLISHER "..."]
#       [CATEGORIES Office ...]    where it is in the menus on linux, see the registered categories of its desktops. Utility without any
#       [OPENS text/plain ...]     what linux offers to open with it, platform::started_with() has the files
#       [SCHEMES notes ...]        and addresses, notes://all
#       [OWN_DLLS]                 it comes with dlls of its own. without this windows only loads its own ones, nobody can put one next to the program
#       [TEST test.cpp ...])       also makes <target>_test, the same program with these in place of main.cpp. ctest runs it, after enable_testing()
#
# on windows all of that is in the .exe, along with a manifest: text is utf-8 there too, also what main() gets, and paths can be long.
# only debug builds open a console. on linux `cmake --install <build>` puts the app into the menus, with --prefix ~/.local just the user's

function(celosui_quoted out text) # for a string in c++, where letters outside of ascii depend on what the compiler takes the file for
    if(NOT text MATCHES "^[A-Za-z0-9 ,.:/_+-]*$")
        string(HEX "${text}" text)
        string(REGEX REPLACE "(..)" "\\\\x\\1" text "${text}")
    endif()
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# the icon in the sizes that windows or the desktops of linux want, as <made>/app.ico or <made>/<size>.png. sizes has those there are
function(celosui_make_icons target icon made sizes)
    get_filename_component(icon ${icon} ABSOLUTE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${icon})
    file(READ ${icon} start LIMIT 24 HEX)
    if(NOT start MATCHES "^89504e470d0a1a0a0000000d49484452(........)(........)$")
        message(FATAL_ERROR "celosui_app(${target}): ${icon} isn't a png")
    endif()
    math(EXPR largest "0x${CMAKE_MATCH_1}")
    math(EXPR height "0x${CMAKE_MATCH_2}")
    if(height GREATER largest)
        set(largest ${height})
    endif()

    set(made_sizes "")
    if(WIN32)
        set(all 16 20 24 32 40 48 64 96 128 256)
    else()
        set(all 16 22 24 32 48 64 128 256 512) # the folders of an icon theme
    endif()
    foreach(size IN LISTS all)
        if(NOT size GREATER largest)
            list(APPEND made_sizes ${size})
        endif()
    endforeach()

    if(CMAKE_CROSSCOMPILING AND NOT CMAKE_CROSSCOMPILING_EMULATOR)
        message(STATUS "celosui_app(${target}): the icon's sizes are made by a program that's built with the app, which needs CMAKE_CROSSCOMPILING_EMULATOR here")
        if(WIN32 OR NOT largest IN_LIST made_sizes)
            set(made_sizes "")
        else()
            set(made_sizes ${largest})
            configure_file(${icon} ${made}/${largest}.png COPYONLY)
        endif()
    elseif(WIN32)
        add_custom_command(OUTPUT ${made}/app.ico COMMAND celosui_icons ${icon} ${made}/app.ico ${made_sizes}
            DEPENDS celosui_icons ${icon} COMMENT "Making the icon of ${target}" VERBATIM)
    else()
        list(TRANSFORM made_sizes REPLACE "(.+)" "${made}/\\1.png" OUTPUT_VARIABLE files)
        add_custom_command(OUTPUT ${files} COMMAND celosui_icons ${icon} ${made} ${made_sizes}
            DEPENDS celosui_icons ${icon} COMMENT "Making the icons of ${target}" VERBATIM)
    endif()
    set(${sizes} "${made_sizes}" PARENT_SCOPE)
endfunction()

function(celosui_app target)
    cmake_parse_arguments(PARSE_ARGV 1 app "OWN_DLLS" "NAME;ID;VERSION;ICON;ABOUT;PUBLISHER" "CATEGORIES;OPENS;SCHEMES;TEST")
    if(NOT app_NAME)
        set(app_NAME ${target})
    endif()
    if(NOT app_ID)
        set(app_ID ${target})
    elseif(NOT app_ID MATCHES "^[A-Za-z0-9._-]+$")
        message(FATAL_ERROR "celosui_app(${target}): the ID ${app_ID} can only have letters, digits, dots, _ and - in it")
    endif()
    if(NOT app_VERSION)
        set(app_VERSION "${PROJECT_VERSION}")
    endif()
    set(templates ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/app)
    set(made ${CMAKE_CURRENT_BINARY_DIR}/celosui_app/${target})

    add_executable(${target} ${app_UNPARSED_ARGUMENTS})
    target_link_libraries(${target} PRIVATE celosui::celosui)
    set(sizes "")
    if(app_ICON)
        celosui_make_icons(${target} ${app_ICON} ${made} sizes)
    endif()

    # what the library is told
    celosui_quoted(name "${app_NAME}")
    celosui_quoted(version "${app_VERSION}")
    set(icon "")
    set(more "")
    if(app_OWN_DLLS)
        string(APPEND more "    platform::own_dlls = true;\n")
    endif()
    if(NOT WIN32 AND sizes) # the windows' icon, also when the app isn't installed
        set(smaller ${sizes})
        list(REMOVE_ITEM smaller 512)
        list(GET smaller -1 size)
        set(icon "#include \"icon.h\"\n")
        string(APPEND more "    platform::icon_png = { celosui_app_icon, (size_t)celosui_app_icon_size };\n")
        file(CONFIGURE OUTPUT ${made}/icon.h CONTENT "#pragma once\n#include <cstdint>\n\nextern const unsigned char* const celosui_app_icon;\nextern const int celosui_app_icon_size;\n")
        set(script ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/embed_file.cmake)
        add_custom_command(OUTPUT ${made}/icon.cpp
            COMMAND ${CMAKE_COMMAND} -DFILE=${made}/${size}.png -DNAME=celosui_app_icon -DOUTPUT=${made}/icon.cpp -DHEADER=icon.h -DBY=celosui_app -P ${script}
            DEPENDS ${made}/${size}.png ${script} COMMENT "Embedding the icon of ${target}" VERBATIM)
        target_sources(${target} PRIVATE ${made}/icon.cpp)
    endif()
    configure_file(${templates}/app.cpp.in ${made}/app.cpp @ONLY)
    target_sources(${target} PRIVATE ${made}/app.cpp)
    set_source_files_properties(${made}/app.cpp ${made}/icon.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

    if(WIN32)
        target_compile_definitions(${target} PRIVATE UNICODE _UNICODE)
        set_target_properties(${target} PROPERTIES WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>)

        foreach(what NAME VERSION ABOUT PUBLISHER)
            string(TOLOWER ${what} to)
            string(REPLACE "\\" "\\\\" ${to} "${app_${what}}")
            string(REPLACE "\"" "\"\"" ${to} "${${to}}")
        endforeach()
        string(REGEX MATCH "^[0-9]+(\\.[0-9]+)*" parts "${app_VERSION}")
        string(REPLACE "." ";" parts "${parts}")
        list(APPEND parts 0 0 0 0)
        set(numbers "")
        foreach(i RANGE 3)
            list(GET parts ${i} part)
            math(EXPR part "${part}") # without zeros in front
            if(part GREATER 65535)
                set(part 65535)
            endif()
            list(APPEND numbers ${part})
        endforeach()
        list(JOIN numbers "," numbers)
        if(sizes)
            set(icon "1 ICON \"${made}/app.ico\"")
            set_source_files_properties(${made}/app.rc PROPERTIES OBJECT_DEPENDS ${made}/app.ico)
            target_sources(${target} PRIVATE ${made}/app.ico)
        endif()
        configure_file(${templates}/app.manifest.in ${made}/app.manifest @ONLY)
        if(NOT MSVC) # its linker takes the manifest and puts its own into it
            string(APPEND icon "\n1 24 \"${made}/app.manifest\"")
        endif()
        configure_file(${templates}/app.rc.in ${made}/app.rc @ONLY)
        target_sources(${target} PRIVATE ${made}/app.rc)
        if(MSVC)
            target_sources(${target} PRIVATE ${made}/app.manifest)
            target_link_options(${target} PRIVATE $<$<NOT:$<CONFIG:Debug>>:/ENTRY:mainCRTStartup>) # main() in place of WinMain()
            if(NOT app_OWN_DLLS)
                target_link_options(${target} PRIVATE $<$<NOT:$<CONFIG:Debug>>:/DEPENDENTLOADFLAG:0x800>) # the dlls it's linked with only come from system32
            endif()
            if(NOT CMAKE_MSVC_RUNTIME_LIBRARY)
                message(STATUS "celosui_app(${target}): it only runs on computers with visual studio's runtime. set(CMAKE_MSVC_RUNTIME_LIBRARY \"MultiThreaded$<$<CONFIG:Debug>:Debug>\") before add_subdirectory() puts that into the .exe")
            endif()
        endif()
        install(TARGETS ${target} RUNTIME DESTINATION . COMPONENT ${target} ${celosui_app_rules})
    else()
        string(REPLACE "\\" "\\\\" name "${app_NAME}")
        string(REPLACE "\\" "\\\\" about "${app_ABOUT}")
        set(types ${app_OPENS})
        foreach(scheme IN LISTS app_SCHEMES)
            list(APPEND types x-scheme-handler/${scheme})
        endforeach()
        if(NOT app_CATEGORIES)
            set(app_CATEGORIES Utility)
        endif()
        set(takes "")
        set(more "Categories=${app_CATEGORIES};")
        if(app_SCHEMES)
            set(takes " %U") # addresses
        elseif(app_OPENS)
            set(takes " %F") # files
        endif()
        if(types)
            string(APPEND more "\nMimeType=${types};")
        endif()
        if(about)
            string(APPEND more "\nComment=${about}")
        endif()
        if(sizes)
            string(APPEND more "\nIcon=${app_ID}")
        endif()
        configure_file(${templates}/app.desktop.in ${made}/app.desktop @ONLY)

        include(GNUInstallDirs)
        install(TARGETS ${target} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT ${target} ${celosui_app_rules})
        install(FILES ${made}/app.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications RENAME ${app_ID}.desktop COMPONENT ${target} ${celosui_app_rules})
        foreach(size IN LISTS sizes)
            install(FILES ${made}/${size}.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps RENAME ${app_ID}.png COMPONENT ${target} ${celosui_app_rules})
        endforeach()
        install(CODE "set(program [[${target}]])\nset(id [[${app_ID}]])\nset(bin [[${CMAKE_INSTALL_BINDIR}]])\nset(share [[${CMAKE_INSTALL_DATADIR}]])" COMPONENT ${target} ${celosui_app_rules})
        install(SCRIPT ${templates}/installed.cmake COMPONENT ${target} ${celosui_app_rules})
    endif()

    get_property(starts DIRECTORY ${CMAKE_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT)
    if(NOT starts) # by visual studio
        set_property(DIRECTORY ${CMAKE_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT ${target})
    endif()

    if(app_TEST AND (BUILD_TESTING OR NOT DEFINED BUILD_TESTING))
        # shaders and fonts that are added to the app later are in it too
        add_executable(${target}_test ${app_TEST} "$<FILTER:$<TARGET_PROPERTY:${target},SOURCES>,EXCLUDE,(^|/)main\\.cpp$>")
        target_include_directories(${target}_test PRIVATE $<TARGET_PROPERTY:${target},INCLUDE_DIRECTORIES>)
        target_compile_definitions(${target}_test PRIVATE $<TARGET_PROPERTY:${target},COMPILE_DEFINITIONS>)
        target_compile_options(${target}_test PRIVATE $<TARGET_PROPERTY:${target},COMPILE_OPTIONS>)
        target_link_libraries(${target}_test PRIVATE $<TARGET_PROPERTY:${target},LINK_LIBRARIES>)
        add_dependencies(${target}_test ${target}) # what's generated is made once
        add_test(NAME ${target} COMMAND ${target}_test)
    endif()
endfunction()
