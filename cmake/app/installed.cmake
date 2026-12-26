# `cmake --install` runs this once an app and its entry for the menus are in place, see celosui_app()
if(CMAKE_INSTALL_PREFIX MATCHES "/_CPack_Packages/") # it only gets packed there
    return()
endif()
cmake_path(ABSOLUTE_PATH bin BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}")
cmake_path(ABSOLUTE_PATH share BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}")
set(there "$ENV{DESTDIR}${share}")

# desktops look for programs in PATH, and leave out the entries of those that aren't there
if(NOT CMAKE_INSTALL_PREFIX MATCHES "^/usr(/local)?/?$")
    file(READ "${there}/applications/${id}.desktop" entry)
    string(REPLACE "\nExec=${program}" "\nExec=\"${bin}/${program}\"" entry "${entry}")
    file(WRITE "${there}/applications/${id}.desktop" "${entry}")
endif()

# some have lists of what's there, which don't change by themselves
if("$ENV{DESTDIR}" STREQUAL "")
    find_program(update_entries update-desktop-database)
    if(update_entries)
        execute_process(COMMAND "${update_entries}" -q "${there}/applications" ERROR_QUIET)
    endif()
    if(EXISTS "${there}/icons/hicolor")
        file(TOUCH "${there}/icons/hicolor")
    endif()
endif()
