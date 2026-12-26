cmake_minimum_required(VERSION 3.21)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW) # what's downloaded below gets the time it was unpacked at, newer versions of cmake warn about it otherwise
endif()
project(celosui LANGUAGES C CXX)

# win32: Win32 window + D3D11, keeps the acrylic blur (windows only)
# glfw:  GLFW window + Vulkan, used on linux and also builds on windows
if(WIN32)
    set(celosui_default_platform win32)
else()
    set(celosui_default_platform glfw)
endif()
set(CELOSUI_PLATFORM ${celosui_default_platform} CACHE STRING "Window and renderer backend: win32 or glfw")
set_property(CACHE CELOSUI_PLATFORM PROPERTY STRINGS win32 glfw)
option(CELOSUI_WAYLAND "Build GLFW with native Wayland support (needs the wayland dev packages), X11 is used when both are available" OFF)

# an app using CelosUI adds this directory (add_subdirectory or FetchContent) and links celosui::celosui, see the README
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(celosui_top_level ON)
else()
    set(celosui_top_level OFF)
endif()
option(CELOSUI_COLOR_EMOJI "Compile in Twemoji for emoji in color, 1.4 MB. Its pictures are CC-BY 4.0, which wants them credited" OFF)
option(CELOSUI_BUILD_EXAMPLES "Build the demo in examples/" ${celosui_top_level})
option(CELOSUI_SHADER_RELOAD "Debug builds compile a shader again when its file is saved, release builds never do" ON)
set(CELOSUI_CJK "" CACHE STRING "Compile in Noto Sans for Japanese, Korean, simplified or traditional Chinese: a list of JP, KR, SC and TC, 4.5 to 8 MB each. A character more than one has is drawn like in the first")
set(CELOSUI_SCRIPTS "" CACHE STRING "Text from right to left and with joined letters, compiled in with Noto Sans for: a list of Arabic, Hebrew, Devanagari, Bengali, Gurmukhi, Gujarati, Tamil, Telugu, Kannada, Malayalam, Sinhala, Thai, Lao, Myanmar and Khmer, 15 to 190 KB each. The last four come with a list of their words too, 65 to 200 KB, so lines break between them. System is without fonts, windows draws them with its own")
option(CELOSUI_BUILD_TESTS "Build the tests and the benchmark" ${celosui_top_level})
option(CELOSUI_WINDOW_TESTS "Also test a real window, which takes the mouse for a few seconds" OFF)

if(MSVC)
    # the c runtime is linked statically, so the only dlls left to load are windows' own. inside an app the app decides, they have to match
    if(celosui_top_level)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    # control flow guard and cet shadow stack support for release builds, set here so the downloaded dependencies get them too
    add_compile_options($<$<NOT:$<CONFIG:Debug>>:/guard:cf>)
    add_link_options($<$<NOT:$<CONFIG:Debug>>:/guard:cf> $<$<NOT:$<CONFIG:Debug>>:/CETCOMPAT>)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # some distributions' compilers add these on their own, others don't, so ask for them explicitly (dependencies included)
    include(CheckCCompilerFlag)
    include(CheckPIESupported)
    check_pie_supported()
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)

    add_compile_options(-fstack-protector-strong)
    foreach(flag -fstack-clash-protection -fcf-protection)
        string(MAKE_C_IDENTIFIER "celosui_has${flag}" has_flag)
        check_c_compiler_flag(${flag} ${has_flag})
        if(${has_flag})
            add_compile_options(${flag})
        endif()
    endforeach()
    # fortify needs optimization, so debug builds go without it
    add_compile_options("$<$<CONFIG:Release,RelWithDebInfo,MinSizeRel>:-U_FORTIFY_SOURCE;-D_FORTIFY_SOURCE=3>")
    add_link_options(-Wl,-z,relro -Wl,-z,now -Wl,-z,noexecstack)
endif()

# freetype draws the characters, see ui/resources/fonts.cpp. it's downloaded and only the modules CelosUI uses are
# compiled, the same list as cUI.vcxproj. external/freetype_config/ holds the ftmodule.h that registers them
include(FetchContent)
FetchContent_Declare(freetype
    URL https://github.com/freetype/freetype/archive/refs/tags/VER-2-14-3.zip
    URL_HASH SHA256=3f624983444f9e9149707853a792dc5a897f3afc9f23a9b8669c03ac564779d1
    SOURCE_SUBDIR none
)
FetchContent_MakeAvailable(freetype)
set(freetype_sources
    src/base/ftsystem.c src/base/ftinit.c src/base/ftdebug.c src/base/ftbase.c
    src/base/ftbbox.c src/base/ftglyph.c src/base/ftbitmap.c src/base/ftsynth.c src/base/ftmm.c
    src/gzip/ftgzip.c
    src/sfnt/sfnt.c src/truetype/truetype.c src/cff/cff.c
    src/psaux/psaux.c src/pshinter/pshinter.c src/psnames/psnames.c
    src/smooth/smooth.c src/autofit/autofit.c
)
list(TRANSFORM freetype_sources PREPEND ${freetype_SOURCE_DIR}/)
add_library(celos_freetype STATIC ${freetype_sources})
target_include_directories(celos_freetype PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/external/freetype_config ${freetype_SOURCE_DIR}/include)
target_compile_definitions(celos_freetype PRIVATE FT2_BUILD_LIBRARY $<$<C_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>)

if(CELOSUI_SCRIPTS)
    # which glyphs a text has and where they go, see ui/resources/shaping.cpp. about 700 KB in the binary, the fonts come on top
    FetchContent_Declare(harfbuzz
        URL https://github.com/harfbuzz/harfbuzz/releases/download/12.3.0/harfbuzz-12.3.0.tar.xz
        URL_HASH SHA256=8660ebd3c27d9407fc8433b5d172bafba5f0317cb0bb4339f28e5370c93d42b7
        SOURCE_SUBDIR none
    )
    FetchContent_Declare(sheenbidi
        URL https://github.com/Tehreer/SheenBidi/archive/refs/tags/v2.9.0.tar.gz
        URL_HASH SHA256=e90ae142c6fc8b94366f3526f84b349a2c10137f87093db402fe51f6eace6d13
        SOURCE_SUBDIR none
    )
    FetchContent_MakeAvailable(harfbuzz sheenbidi)
    add_library(celos_shaping STATIC ${harfbuzz_SOURCE_DIR}/src/harfbuzz.cc ${sheenbidi_SOURCE_DIR}/Source/SheenBidi.c)
    target_compile_features(celos_shaping PRIVATE cxx_std_17)
    target_include_directories(celos_shaping PUBLIC ${harfbuzz_SOURCE_DIR}/src ${sheenbidi_SOURCE_DIR}/Headers PRIVATE ${sheenbidi_SOURCE_DIR}/Source)
    target_compile_definitions(celos_shaping PRIVATE HB_TINY SB_CONFIG_UNITY)
    if(MSVC)
        target_compile_options(celos_shaping PRIVATE /bigobj)
    endif()
endif()

set(font_sources # written by ui/resources/embed_resources.cmake
    ui/resources/font_data/jetbrains_mono.cpp
    ui/resources/font_data/noto_emoji.cpp
    ui/resources/font_data/noto_math.cpp
    ui/resources/font_data/noto_sans.cpp
    ui/resources/font_data/noto_symbols.cpp
    ui/resources/font_data/poppins_bold.cpp
    ui/resources/font_data/poppins_italic.cpp
    ui/resources/font_data/poppins_regular.cpp
)

set(celosui_sources
    ui/basics.cpp
    ui/accessibility/accessibility.cpp
    ui/core/core.cpp
    ui/core/costs.cpp
    ui/core/surfaces.cpp
    ui/core/changes.cpp
    ui/core/drawing.cpp
    ui/debug/debug.cpp
    ui/effects/effects.cpp
    ui/effects/parameters.cpp
    ui/effects/reload.cpp
    ui/effects/source.cpp
    ui/functions.cpp
    ui/idle.cpp
    ui/state.cpp
    ui/initialize.cpp
    ui/input.cpp
    ui/inputsystem.cpp
    ui/open_link.cpp
    ui/run.cpp
    ui/shortcuts.cpp
    ui/sorting.cpp
    ui/ui.cpp
    ui/window_drag.cpp
    ui/windows.cpp
    ui/testing/testing.cpp
    ui/render/background.cpp
    ui/render/groupbox.cpp
    ui/render/panel.cpp
    ui/render/copied.cpp
    ui/render/draw_list.cpp
    ui/render/drop_place.cpp
    ui/render/shapes.cpp
    ui/render/tabs.cpp
    ui/render/text.cpp
    ui/render/titlebar.cpp
    ui/resources/breaks.cpp
    ui/resources/default_fonts.cpp
    ui/resources/emoji.cpp
    ui/resources/fonts.cpp
    ui/resources/images.cpp
    ui/resources/loading.cpp
    ui/resources/pictures.cpp
    ui/resources/read_picture.cpp
    ui/resources/save_png.cpp
    ui/resources/shaping.cpp
    ui/resources/typeface.cpp
    ui/resources/system_fonts.cpp
    ui/resources/textures.cpp
    ui/resources/words.cpp
    ui/style/accents.cpp
    ui/style/animations.cpp
    ui/style/presets.cpp
    ui/style/tab_switch.cpp
    ui/style/theme_file.cpp
    ui/style/theme_setup.cpp
    ui/style/tokens.cpp
    ui/system/app.cpp
    ui/system/as_text.cpp
    ui/system/files.cpp
    ui/system/folders.cpp
    ui/system/file_window.cpp
    ui/system/hotkeys.cpp
    ui/system/notices.cpp
    ui/system/own_folder.cpp
    ui/system/paths.cpp
    ui/system/places.cpp
    ui/system/saved.cpp
    ui/system/settings.cpp
    ui/system/starts.cpp
    ui/system/take_files.cpp
    ui/system/tray.cpp
    ui/layout/layout.cpp
    ui/tools/code_places.cpp
    ui/tools/costs_page.cpp
    ui/tools/inspect.cpp
    ui/tools/look_page.cpp
    ui/tools/shaders_page.cpp
    ui/tools/theme_values.cpp
    ui/tools/values.cpp
    ui/tools/widgets_page.cpp
    ui/tools/tools.cpp
    ui/code/compare.cpp
    ui/code/languages.cpp
    ui/code/patch.cpp
    ui/code/read_code.cpp
    ui/markdown/document_layout.cpp
    ui/markdown/draw_document.cpp
    ui/markdown/read.cpp
    ui/markdown/read_text.cpp
    ui/markdown/view.cpp
    ui/widgets/add_rect_filled_half_rounded.cpp
    ui/widgets/button.cpp
    ui/widgets/attachments.cpp
    ui/widgets/card.cpp
    ui/widgets/checkbox.cpp
    ui/widgets/color_edit.cpp
    ui/widgets/combo.cpp
    ui/widgets/disabled.cpp
    ui/widgets/drag.cpp
    ui/widgets/image.cpp
    ui/widgets/picture.cpp
    ui/widgets/segmented.cpp
    ui/widgets/shortcut.cpp
    ui/widgets/slider.cpp
    ui/widgets/swatches.cpp
    ui/widgets/custom.cpp
    ui/widgets/dialog.cpp
    ui/widgets/diff.cpp
    ui/widgets/fold.cpp
    ui/widgets/icon_button.cpp
    ui/widgets/menu.cpp
    ui/widgets/progress.cpp
    ui/widgets/suggestions.cpp
    ui/widgets/table.cpp
    ui/widgets/table_columns.cpp
    ui/widgets/table_rows.cpp
    ui/widgets/toast.cpp
    ui/widgets/tooltip.cpp
    ui/widgets/underline_tabs.cpp
    ui/widgets/tab_button.cpp
    ui/widgets/list.cpp
    ui/widgets/ordered.cpp
    ui/widgets/markdown.cpp
    ui/widgets/text_box.cpp
    ui/widgets/text_item.cpp
    ui/widgets/toggle.cpp
    ui/widgets/functions/render_frame_animated.cpp
    ui/widgets/functions/render_frame_border_animated.cpp
    ui/widgets/functions/render_frame_border_color.cpp
)

if(CELOSUI_PLATFORM STREQUAL "win32")
    if(NOT WIN32)
        message(FATAL_ERROR "CELOSUI_PLATFORM=win32 only builds on windows, use glfw")
    endif()

    list(APPEND celosui_sources
        ui/win32/d3d_create.cpp
        ui/win32/effects_d3d11.cpp
        ui/win32/file_dialog.cpp
        ui/win32/given_win32.cpp
        ui/win32/hotkeys_win32.cpp
        ui/win32/icons.cpp
        ui/win32/notices_win32.cpp
        ui/win32/platform_win32.cpp
        ui/win32/preview.cpp
        ui/win32/renderer_d3d11.cpp
        ui/win32/starts_win32.cpp
        ui/win32/tray_win32.cpp
        ui/win32/ui_automation.cpp
        ui/win32/window_effects.cpp
        ui/win32/window_functions.cpp
    )

    # shaders are compiled at build time by fxc from the windows sdk, preferably the sdk version this build targets
    get_filename_component(windows_kits_root "[HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots;KitsRoot10]" ABSOLUTE)
    file(GLOB windows_sdk_bin_dirs LIST_DIRECTORIES true "${windows_kits_root}/bin/10.*")
    list(SORT windows_sdk_bin_dirs COMPARE NATURAL ORDER DESCENDING)
    list(TRANSFORM windows_sdk_bin_dirs APPEND /x64)
    find_program(CELOSUI_FXC fxc HINTS "${windows_kits_root}/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64" ${windows_sdk_bin_dirs} REQUIRED)
elseif(CELOSUI_PLATFORM STREQUAL "glfw")
    set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_WAYLAND ${CELOSUI_WAYLAND} CACHE BOOL "" FORCE)
    file(SHA256 ${CMAKE_CURRENT_SOURCE_DIR}/external/glfw_patch/patch.cmake glfw_patch) # when it changes glfw is patched again
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/external/glfw_patch/patch.cmake)
    FetchContent_Declare(glfw
        URL https://github.com/glfw/glfw/archive/refs/tags/3.4.tar.gz
        URL_HASH SHA256=c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01
        PATCH_COMMAND ${CMAKE_COMMAND} -D version=${glfw_patch} -P ${CMAKE_CURRENT_SOURCE_DIR}/external/glfw_patch/patch.cmake # an alpha channel for vulkan windows on x11, what window managers ask and input methods
    )
    # headers and volk are only downloaded, their own cmake projects aren't needed (SOURCE_SUBDIR has no CMakeLists.txt)
    FetchContent_Declare(vulkan_headers
        URL https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/vulkan-sdk-1.3.296.0.tar.gz
        URL_HASH SHA256=1e872a0be3890784bbe68dcd89b7e017fed77ba95820841848718c98bda6dc33
        SOURCE_SUBDIR none
    )
    FetchContent_Declare(volk
        URL https://github.com/zeux/volk/archive/refs/tags/vulkan-sdk-1.3.296.0.tar.gz
        URL_HASH SHA256=8ffd0e81e29688f4abaa39e598937160b098228f37503903b10d481d4862ab85
        SOURCE_SUBDIR none
    )
    FetchContent_MakeAvailable(glfw vulkan_headers volk)

    # shaders are compiled at build time to spir-v by glslangValidator (glslang-tools package, or the vulkan sdk on windows)
    find_program(CELOSUI_GLSLANG glslangValidator HINTS $ENV{VULKAN_SDK}/bin REQUIRED)

    list(APPEND celosui_sources
        ui/glfw/atspi.cpp
        ui/glfw/blur_x11.cpp
        ui/glfw/dbus.cpp
        ui/glfw/desktop.cpp
        ui/glfw/drag_x11.cpp
        ui/glfw/effects_vulkan.cpp
        ui/glfw/given_x11.cpp
        ui/glfw/hotkeys_portal.cpp
        ui/glfw/hotkeys_x11.cpp
        ui/glfw/ibus.cpp
        ui/glfw/input_method_x11.cpp
        ui/glfw/keys_glfw.cpp
        ui/glfw/listener_x11.cpp
        ui/glfw/offscreen_vulkan.cpp
        ui/glfw/platform_glfw.cpp
        ui/glfw/front_x11.cpp
        ui/glfw/notices_dbus.cpp
        ui/glfw/portal.cpp
        ui/glfw/preview_x11.cpp
        ui/glfw/queue_vulkan.cpp
        ui/glfw/renderer_vulkan.cpp
        ui/glfw/scroll_x11.cpp
        ui/glfw/selection_x11.cpp
        ui/glfw/starts_unix.cpp
        ui/glfw/textures_vulkan.cpp
        ui/glfw/tray_dbus.cpp
        ui/glfw/tray_menu_x11.cpp
        ui/glfw/tray_x11.cpp
        ui/glfw/vulkan_create.cpp
        ui/glfw/window_vulkan.cpp
    )
    if(WIN32)
        list(APPEND celosui_sources ui/win32/hotkeys_win32.cpp ui/win32/starts_win32.cpp) # they don't need the rest of what's there
    endif()
    set(other_sources ${volk_SOURCE_DIR}/volk.c)
else()
    message(FATAL_ERROR "unknown CELOSUI_PLATFORM '${CELOSUI_PLATFORM}', use win32 or glfw")
endif()

add_library(celosui STATIC ${celosui_sources} ${font_sources} ${other_sources})
add_library(celosui::celosui ALIAS celosui)
target_compile_features(celosui PUBLIC cxx_std_20)
target_include_directories(celosui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}) # #include <ui/ui.h>
target_link_libraries(celosui PRIVATE celos_freetype)
if(WIN32)
    target_link_libraries(celosui PRIVATE dwrite) # ui/resources/system_fonts.cpp
endif()

# ui/pch.h is force-included into our sources (the vcxproj does the same), volk and the font data build without it
target_precompile_headers(celosui PRIVATE ui/pch.h)
set_source_files_properties(${other_sources} ${font_sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

include(cmake/celosui_download.cmake)
include(cmake/celosui_embed_font.cmake)
set(cjk_JP_hash dff723ba59d57d136764a04b9b2d03205544f7cd785a711442d6d2d085ac5073)
set(cjk_KR_hash 69975a0ac8472717870aefeab0a4d52739308d90856b9955313b2ad5e0148d68)
set(cjk_SC_hash faa6c9df652116dde789d351359f3d7e5d2285a2b2a1f04a2d7244df706d5ea9)
set(cjk_TC_hash 5bab0cb3c1cf89dde07c4a95a4054b195afbcfe784d69d75c340780712237537)
set(optional_includes "")
set(optional_calls "")
foreach(language IN LISTS CELOSUI_CJK)
    if(NOT cjk_${language}_hash)
        message(FATAL_ERROR "CELOSUI_CJK has '${language}', it takes JP, KR, SC and TC")
    endif()
    set(cjk_file ${CMAKE_CURRENT_BINARY_DIR}/_deps/NotoSans${language}-Regular.otf)
    celosui_download(https://raw.githubusercontent.com/notofonts/noto-cjk/Sans2.004/Sans/SubsetOTF/${language}/NotoSans${language}-Regular.otf
        ${cjk_file} ${cjk_${language}_hash})
    string(TOLOWER noto_sans_${language} cjk_name)
    celosui_embed_font(celosui ${cjk_name} ${cjk_file})
    string(APPEND optional_includes "#include <celosui_fonts/${cjk_name}.h>\n")
    string(APPEND optional_calls "    resources::fonts::add_fallback(resources::font_data::${cjk_name}, resources::font_data::${cjk_name}_size, cjk_scale);\n")
endforeach()
if(CELOSUI_SCRIPTS)
    target_link_libraries(celosui PRIVATE celos_shaping)
    target_compile_definitions(celosui PRIVATE CELOSUI_SCRIPTS)
endif()
foreach(script IN LISTS CELOSUI_SCRIPTS)
    if(script STREQUAL "System")
        continue()
    endif()
    set(script_file ${CMAKE_CURRENT_SOURCE_DIR}/assets/scripts/NotoSans${script}-Regular.ttf)
    if(NOT EXISTS ${script_file})
        message(FATAL_ERROR "CELOSUI_SCRIPTS has '${script}', it takes the scripts in assets/scripts/ and System")
    endif()
    string(TOLOWER noto_sans_${script} script_name)
    celosui_embed_font(celosui ${script_name} ${script_file})
    string(APPEND optional_includes "#include <celosui_fonts/${script_name}.h>\n")
    string(APPEND optional_calls "    resources::fonts::add_fallback(resources::font_data::${script_name}, resources::font_data::${script_name}_size);\n")
    set(words_file ${CMAKE_CURRENT_SOURCE_DIR}/assets/scripts/${script}.words) # where a line can break when there are no spaces, see ui/resources/words.cpp
    if(EXISTS ${words_file})
        string(TOLOWER words_${script} words_name)
        celosui_embed_font(celosui ${words_name} ${words_file})
        string(APPEND optional_includes "#include <celosui_fonts/${words_name}.h>\n")
        string(APPEND optional_calls "    resources::breaks::add_words(resources::font_data::${words_name}, resources::font_data::${words_name}_size);\n")
    endif()
endforeach()
if(CELOSUI_COLOR_EMOJI)
    set(emoji_file ${CMAKE_CURRENT_BINARY_DIR}/_deps/Twemoji.Mozilla.ttf)
    celosui_download(https://github.com/mozilla/twemoji-colr/releases/download/v0.7.0/Twemoji.Mozilla.ttf
        ${emoji_file} 6d90152ee0d29e82fe2a87793af5aa4b7ad13e6538360889e141e81ed299ee8e)
    celosui_embed_font(celosui twemoji ${emoji_file})
    string(APPEND optional_includes "#include <celosui_fonts/twemoji.h>\n")
    string(APPEND optional_calls "    resources::fonts::use_emoji(resources::font_data::twemoji, resources::font_data::twemoji_size);\n")
endif()
# what initialize::fonts() adds after its own
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/celosui_fonts/celosui_fonts/optional.h CONTENT "#pragma once
${optional_includes}
static void add_optional_fonts() {
    using namespace celosia;
    [[maybe_unused]] const float cjk_scale = 1.15f; // they're drawn small for their size
${optional_calls}}
")
target_include_directories(celosui PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/celosui_fonts)

include(cmake/celosui_add_shader.cmake)
foreach(effect gradient glow noise)
    celosui_add_shader(celosui ui/shaders/${effect}.hlsl OWN_MAIN DEPENDS ui/shaders/batched.hlsli)
endforeach()
celosui_add_shader(celosui ui/shaders/background.hlsl OWN_MAIN)
celosui_add_shader(celosui ui/shaders/blur.hlsl OWN_MAIN BACKDROP)
foreach(pass cover halve soften place drawing) # what the renderers run before a blur, and what draws everything that isn't an effect
    if(pass STREQUAL "cover" OR pass STREQUAL "place")
        set(stage vertex)
    else()
        set(stage pixel)
    endif()
    celosui_compile_shader(${pass} ui/shaders/${pass}.hlsl ${stage} header array DEPENDS
        ${CMAKE_CURRENT_SOURCE_DIR}/ui/shaders/effect.hlsli ${CMAKE_CURRENT_SOURCE_DIR}/ui/shaders/batched.hlsli)
    target_sources(celosui PRIVATE ${header})
endforeach()
target_include_directories(celosui PRIVATE ${CMAKE_CURRENT_BINARY_DIR}) # they're included as shaders/<name>_dxbc.h or _spirv.h
if(CELOSUI_SHADER_RELOAD)
    target_compile_definitions(celosui PUBLIC $<$<CONFIG:Debug>:CELOSUI_SHADER_RELOAD>)
endif()

if(CELOSUI_PLATFORM STREQUAL "win32")
    foreach(pass clear drawing_mask)
        celosui_compile_shader(${pass} ui/shaders/${pass}.hlsl pixel header array DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ui/shaders/drawing.hlsl
            ${CMAKE_CURRENT_SOURCE_DIR}/ui/shaders/effect.hlsli ${CMAKE_CURRENT_SOURCE_DIR}/ui/shaders/batched.hlsli)
        target_sources(celosui PRIVATE ${header})
    endforeach()
    target_compile_definitions(celosui PRIVATE UNICODE _UNICODE) # same character set as the vcxproj
    target_link_libraries(celosui PRIVATE d3d11 dcomp dwmapi imm32 runtimeobject uiautomationcore)
else()
    target_include_directories(celosui PRIVATE ${vulkan_headers_SOURCE_DIR}/include ${volk_SOURCE_DIR})
    target_link_libraries(celosui PRIVATE glfw ${CMAKE_DL_LIBS})
    if(NOT WIN32)
        find_package(X11 REQUIRED) # for blur_x11.cpp, drag_x11.cpp and preview_x11.cpp
        target_link_libraries(celosui PRIVATE X11::X11 X11::Xext)
    endif()
endif()

if(MSVC)
    target_compile_options(celosui PRIVATE /MP)
endif()

include(cmake/celosui_app.cmake)
add_executable(celosui_icons EXCLUDE_FROM_ALL cmake/app/icons.cpp) # it makes the icons of the apps while they're built
target_link_libraries(celosui_icons PRIVATE celosui)

if(CELOSUI_BUILD_TESTS)
    enable_testing()
endif()

if(CELOSUI_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

if(CELOSUI_BUILD_TESTS)
    add_subdirectory(tests)
    add_subdirectory(benchmark)
endif()
