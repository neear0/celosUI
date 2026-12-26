# CelosUI
A C++ immediate mode UI framework for Windows (Win32 + DirectX 11) and Linux (GLFW + Vulkan). CelosUI has its own core (input, ids, layout, and the window, scroll areas and popups items go on), widgets, themes, animations, shader effects, font and image handling, and the window itself. It started on top of Dear ImGui and has replaced all of it, down to the draw lists, fonts and renderers.

| | |
|---|---|
| ![dark theme](assets/preview.png) | ![light theme with the color picker open](assets/preview_light.png) |
| Dark theme | Light theme, color picker open |
| ![minimal groupbox titles](assets/preview_minimal.png) | ![combo open with a blue main color](assets/preview_combo.png) |
| Minimal groupbox titles | A blue main color, combo open |
| ![graphite theme](assets/preview_graphite.png) | ![shaders on widgets, text and pictures](assets/preview_shaders.png) |
| Graphite, a flat theme without effects | Shaders on widgets, text and pictures (`examples/shaders/`) |

## Features
* A core of its own (`celosia::core`): ids, the mouse over items, layout, and the surfaces items go on, each with its own draw list
* An app is two short files: `ui::run()` is its whole `main()`, and `celosui_app()` in CMake gives it an icon, a name and a version, in Windows and in the menus of Linux
* Animations that step evenly whatever the frame rate
* New and improved widgets: buttons, checkboxes, combo, color picker (`widgets::color_edit`), slider (`widgets::slider_float`), images (`widgets::image`), tab buttons, groupboxes
* Tabs that lay themselves out (`render::tabs`, vertical or horizontal)
* Map variables: widgets that keep their value in `variables::config` by label (`widgets::checkbox_map`)
* Themes: dark, light and graphite, a flat one without any effects, eased between when switched
* Text boxes with selection, undo, the clipboard, a right-click menu and input methods, that stay fast with a megabyte of text in them
* Tables with a million rows that are sorted, searched and picked from while it goes on at full speed, with columns the user arranges
* Anything can be dragged to somewhere else with a line of code at either end, and lists have rows the user puts in another order, with the mouse or the keyboard
* Markdown with headings, lists, tables, code and links, also while it's still being written
* Code in 69 languages with its words in colors, and what changed between two versions of it
* The rest of a chat: a message box with commands, rows for what's being done, cards with a question that has to be answered first
* Every color, size and speed of the widgets can be changed, in a theme, for a part of the window or for one widget, and an app can draw a widget itself
* Shader effects: gradients, glow, frosted glass blur, an animated background and film grain
* Shaders of your own on any widget, from one function in one file, reloaded while the app runs in debug builds. A line in a theme's file puts them where they go
* Borderless, translucent window with the OS blur behind it (Windows, KDE Plasma on Linux) or the shader background
* Text in any size with accents, Greek, Cyrillic, arrows, symbols and emoji, and Chinese, Japanese, Korean, Arabic, Hebrew, Hindi and more with a build setting. FreeType draws each character the first time it shows
* A whole UI from right to left with one setting, for Arabic and Hebrew
* Fonts and images compiled into the executable
* Pictures from files, photos too, read in the background and only as large as they show, so a folder full of them neither stops the app nor fills its memory
* Smooth scrolling, on a touchpad as far as the fingers go and on by itself after a push
* The system's own window to pick files, folders and where to save, without the app standing still, and one of its own where the system has none
* Notifications with buttons, and an icon next to the clock with a menu that's written like any other
* Shortcuts in one line, `input::shortcut("Ctrl+S")`, on every keyboard layout, also ones that work while another program is in front, and a widget to pick them with
* What the user set and where the windows were is there again the next time, with a line for each, and starting the app while it runs brings its window to the front
* Idles when nothing moves: a frame that would look the same isn't drawn, and the window then waits for an event
* Tools in the app itself, like a browser's: what its frames cost, what keeps it awake, and its look and its shaders to change while it runs
* Keyboard navigation: tab and shift+tab go through the items, the arrows to the nearest one that way, page up, page down, home and end scroll and take it along, enter and space press it, the menu key opens what a right click does, escape closes a popup. A ring in the accent slides to the item the keyboard is on, what it moves to scrolls into view, and a slider takes left and right, the color picker all four (shift for bigger steps). `core::keyboard_nav` turns it off
* Screen readers can read and use it on Windows and Linux, and it follows the system's reduced motion and high contrast
* A window without a system frame that can be moved, resized from its edges, maximized and full screen
* Scales with the display: `platform::create()` sizes the window, fonts and style to the monitor's DPI (`style::scale`)
* Input from the window's own events (`celosia::input`, a click too quick for one frame isn't lost) and keys anywhere, also while the window isn't focused (`inputsystem`)
* DirectX 11 (Windows) and Vulkan (Linux)

## Building
**Windows (Visual Studio):** open `cUI.sln` and build. This uses Win32 + DirectX 11. Shaders of your own also need "C++ CMake tools for Windows", which Visual Studio installs along with C++ unless it's unticked.

**CMake (Windows and Linux):**
```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```
CMake picks the backend with `CELOSUI_PLATFORM`:
* `win32`: Win32 + DirectX 11, the default on Windows. The OS blurs the desktop behind the window here and with `glfw` on KDE Plasma, everywhere else the shader background is used.
* `glfw`: GLFW + Vulkan, the default on Linux. It also builds on Windows, without what only `win32` has there: the system's file window and notifications, the icon next to the clock, screen readers and the keys for snapping. GLFW, the Vulkan headers and [volk](https://github.com/zeux/volk) are downloaded while configuring, so Vulkan only has to be installed as a driver.

On Linux you need a compiler, CMake, the X11 development packages and a Vulkan driver. On Debian/Ubuntu:
```
sudo apt install build-essential cmake libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxi-dev glslang-tools mesa-vulkan-drivers
```
The window runs through X11 (XWayland on Wayland desktops), because Wayland doesn't let windows move themselves or stay on top. `-DCELOSUI_WAYLAND=ON` additionally builds GLFW's native Wayland support, which also needs `libwayland-dev libxkbcommon-dev wayland-protocols`.

GLFW is patched after it's downloaded (`external/glfw_patch/patch.cmake`) so its Vulkan windows on X11 get a visual with an alpha channel, which lets a compositor show the desktop through the window. When KWin (KDE Plasma) can blur, it's asked to blur behind the window through its `_KDE_NET_WM_BLUR_BEHIND_REGION` hint, on Plasma's X11 session and through XWayland on its Wayland session. Other compositors have no way for a window to ask for it (picom and Hyprland blur translucent windows from their own config), so they get the shader background.

[FreeType](https://freetype.org) rasterizes the fonts. It's downloaded while building (CMake) or before the first build (Visual Studio, into `.deps/`), its hash is checked, and only the modules for TrueType and OpenType fonts are compiled.

Shaders (`ui/shaders/*.hlsl`) are compiled at build time and embedded as well, nothing is compiled at runtime. Visual Studio and the Windows CMake build use `fxc` from the Windows SDK, the Linux build uses `glslangValidator` from `glslang-tools` (the GLFW build on Windows takes it from the Vulkan SDK).

## Tests and the benchmark
Both draw off-screen (`platform::create_offscreen()`), so they need a Vulkan or Direct3D 11 driver but no display. A software one will do, like Mesa's.
```
ctest --test-dir build -C Release
build/celosui_benchmark
```
`tests/checks.cpp` feeds input into the UI and checks what it does. `celosui_benchmark` measures frames of the demo in a few situations: the time for building the UI, handing it to the GPU and drawing it, the draw calls, how many pixels are drawn and copied for the glass, and the memory allocations. Most situations draw all of every frame, the ones that say "in parts" only what changed, like an app does. `ctest` fails when one of those counts goes over `benchmark/limits.txt`. `--start` measures how long the demo takes from being started to its first frame, `--window` a real window, `--shaders` what each shader costs the GPU, `--capture dir` saves a picture of each scene to compare before and after a change, `--save benchmark/limits.txt` sets new limits.

### Testing your app
The helpers in `ui/testing/testing.h` use your app's window the way a person would, without opening one. `celosui_app(app main.cpp window.cpp TEST test.cpp)` builds such a test along with the app. Things are found by what's written on them:
```cpp
#include <ui/testing/testing.h>

if (!testing::start())                // draws off-screen
    return 1;
testing::t_app app(my_window);        // what you give ui::render()
app.fill("Name", "Ada");
app.click("Create account");          // broken when it isn't there, is disabled or something is over it
testing::check(app.has("Welcome, Ada"), "a filled in form makes an account");
app.same_as("tests/welcome.png");     // compares it with a picture from before, and saves a different one next to it
return testing::finish();
```
There's also `press("Ctrl+S")`, `type()`, `set()`, `hover()`, `drag()`, `wheel()`, `fingers()`, `value()`, `resize()`, `everything()` and more, and `app.window("Settings").click("Wifi")` does it in another window the app opened. Each `t_app` starts from nothing, `variables::config` included. Time goes on frame by frame and animations are off, so a test takes milliseconds and comes out the same every time. `examples/testing/` is a small app with its test. With a test framework of your own, `testing::on_broken` gets what went wrong instead of it being printed.

Underneath, `ui::fixed_step` makes every frame take the same time, `input::add_*()` feeds in input, `ui::build()` makes a frame without showing it and `platform::capture()` reads back the last one drawn.

## Tools
F12 in a debug build opens a window that looks into the app's while it runs, `tools::open()` does it in any build:
* **Widgets**: what each thing in the window is. "Point at it", or shift + F12 in the app, and a click there picks one without using it, and so does the list of everything in the window. It says what it's called, what it's in, how large it is and which state it's in, the line of your code that makes it, and every value of the theme it's drawn with right now, to change right there. That works for what an app draws itself, too. It also says when a screen reader couldn't tell what something is, and when two things share a label. A click on the line of code copies it, or opens it when `CELOSUI_EDITOR` is set, to `code -g {file}:{line}` for example.
* **Look**: every color, size, font and speed there is, found by its name and changed while the app runs. Colors are picked, the theme's own among them, or typed like in a file: `accent alpha 0.3`. Holding a name down makes what uses it blink in the app. What's changed can be put back value by value, it's still there after the app went to another theme and back, and "Save" makes a [theme file](#themes-in-files) of it, or saves right into the one the app watches.
* **Shaders**: the ones in the window with their parameters, and the line of code that gives them those. Other values can be tried out until the app is closed, "Copy as code" is what to write when they're right. Any shader of the app can be put on all buttons, tabs or panels to see how it looks there. That's in the theme then, and in its file once it's saved on the Look page. Holding "Where it is" down shows where it is, and the time can go slower or stand still. What the compiler finds wrong in one that was just saved is on top, with the lines around it. A comment behind a parameter explains it here too, and says how far its slider goes when it has `0 to 2` or `up to 8` in it.
* **Costs**: what the last frames took on the processor and on the graphics card, and which part of the window was drawn again. When an app doesn't rest it says why, by name: "Working, a progress bar", a shader that moves, something the app draws itself. Pointing at a frame in the graph shows what that one took, a click keeps it there. "Copy as text" is for comparing before and after, or for asking somebody.

![the tools with a toggle of the demo picked, and the outline around it in the demo](assets/preview_tools.png)

An app that doesn't call `tools::open()` doesn't have any of it in its release build. While they're closed nothing is counted.

To find out which values something is drawn with, the tools call the function that draws the window some more times, about a hundred, with other values of the theme in each. Nobody sees these frames, they get no input and nothing of them stays. What shouldn't happen in them, like an app that counts its own frames, can be left out while `core::trial` is true.

## The demo
The demo is in `examples/demo/`: the window is `demo::window()` in `main_window.cpp`, with the sidebar's tabs in `sidebar.cpp`:
* **Widgets**: buttons, checkboxes, a combo, a slider and a toggle, and an image, in a 2x2 grid of groupboxes
* **Appearance**: a settings page for the look, presets first and the picker and sliders for going further, all only as far as `style::limits` lets them (see Effects)
  * Style: the theme (dark, light or graphite), the accent (a row of presets and the color picker, it changes the accent everywhere), the groupbox title style (`style::groupbox::title_style`, full or minimal, the theme leaves it as it is), the film grain and keyboard navigation
  * Glass: the background (the OS blur or the shader background, only where the OS can blur: Windows, and KDE Plasma on Linux), the glass presets (clear, frosted, solid), a slider for how strong the frosted glass blurs and one for how much the window covers the desktop with the OS blur

## Using it
CMake builds CelosUI as a library. Add its folder to your project, or let CMake download it with FetchContent. Then a whole app is a `CMakeLists.txt`
```cmake
cmake_minimum_required(VERSION 3.21)
project(notes VERSION 1.0.0)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>") # the .exe needs nothing else on the computers it runs on

add_subdirectory(celosUI)
celosui_app(notes main.cpp NAME "My notes")
celosui_add_shader(notes shaders/aurora.hlsl) # a shader of your own, see Effects
```
and a `main.cpp`:
```cpp
#include <ui/ui.h>

static void window() { // the app's window, drawn every frame
    celosia::window::begin("notes", { 0, 0 }, celosia::ui::size);
    celosia::render::background();
    celosia::render::titlebar();
    celosia::render::groupbox::area({ { 0, celosia::style::titlebar::height }, celosia::ui::size }); // where the groupboxes go
    // ...
    celosia::window::end();
}

int main() {
    return celosia::ui::run("My notes", window);
}
```
`ui::run()` opens the window in the middle of the screen and shows it until it's closed. When it can't be opened, because there's no driver for the graphics card for example, a message says so. The demo is left out this way, `CELOSUI_BUILD_EXAMPLES` turns it back on.

An app builds its whole UI for every frame, and CelosUI finds out what's different from the last one: only those parts of the window are drawn, and nothing at all when it's the same. There's nothing to tell it. Only what an app draws with a callback of its own in the draw list can be anywhere, so a frame with one is drawn as a whole.

Once nothing moves, `platform::poll()` waits for an event before the next one, at most `ui::idle_interval` seconds (0.1), after which the UI is built once to see if the app has something new to show. `ui::wake()` ends the wait right away, from any thread. The animated background and the sliding titles move 15 times a second, and pause while the window isn't focused.

What another thread has for the UI goes there with `ui::call()`. The function runs between two frames, so nothing needs a lock:
```cpp
std::thread([] {
    const std::string answer = ask_server();            // takes a while
    ui::call([answer] { messages.push_back(answer); }); // the window shows it right away
}).detach();
```

The window opens with its first frame in it. What it shows is ready by then: shaders and images are made on other threads while the app starts, and a frame only waits for the ones it shows. So however many an app has, it doesn't start later.

Input is read right after the last frame showed, so a click or key is on screen with the next one. `platform::low_latency = false` before `ui::run()` lets up to three frames wait in line instead, for a graphics card that can't keep up with the display.

The window stays above others, `platform::topmost = false` before `ui::run()` turns that off.

Inside the window, a widget is a call that draws it and says what happened to it:
```cpp
render::groupbox::begin("Groupbox B", "Checkboxes"); // two stacked in the area, or render::groupbox::fullscreen / four (a 2x2 grid) as the 3rd argument
widgets::checkbox_map("Checkbox 0");             // value lives in variables::config::bools["Checkbox 0"]
widgets::color_edit("Main Color", color);        // float[4]
widgets::slider_float("Size", &size, 0.f, 10.f); // float, dragged between 0 and 10
widgets::image("test", { 0, 0 }, 8.f);       // 0, 0 is the image's own size
render::groupbox::end();
```
Text is typed into a `std::string` of the app's, which it can change at any time:
```cpp
if (widgets::text_box("Search", &query, { .hint = "Name or tag" }).submitted) search(query); // enter was pressed, the result itself is true when the text changed
widgets::text_box("Password", &password, { .password = true });
widgets::text_area("Notes", &notes, 6);          // 6 lines, it wraps and scrolls. 0 is as many as there's room for
widgets::number("Port", &port, 1, 65535);        // int or float, typed or stepped with the up and down arrows
```
The cursor stays where it was in the text when the app changes it, and goes behind what's put in right there, so it can put the spaces into a card number while that's typed in. A megabyte in a `text_area()` costs a frame about as much as a short text, only the lines around what changed are worked out again.
`widgets::t_text_options` has the rest: a limit, which characters are allowed, read only. `core::edit(core::id("Search"))` puts the keyboard in one, and `core::typing()` is true while it's in any. What an input method puts together (Chinese, Japanese, Korean) shows where it's typed, with its list next to it. On Linux that goes for IBus and Fcitx.

A right click on a text box, or the menu key, opens a menu with undo, cut, copy, paste, delete and select all. A menu of your own takes its place, and can have the same in it:
```cpp
if (menu::context()) {        // after the text box
    widgets::text_items();    // in any other menu it's about the text box that was typed into last
    menu::separator();
    if (menu::item("Insert the date")) widgets::type(core::id("Notes"), today());
    menu::end();
}
```
`widgets::text_words` has its words for another language. On Linux the middle button types what's selected, in this app or any other, unless the desktop has that turned off.

The message box of a chat gets taller with its text, and commands or names can be picked while they're typed:
```cpp
const widgets::t_text_result typed = widgets::text_area("##message", &message, 1, { .hint = "Type / for commands", .enter_submits = true, .max_lines = 8 });
const std::vector<const char*> fitting = commands_like(typed.word);  // what's before the cursor up to a space, "/he" or "@an"
if (const int i = widgets::suggestions("Commands", fitting.data(), (int)fitting.size()); i >= 0) // a list under or over it. up and down go through it, enter picks
    widgets::complete(fitting[i]);                                   // in place of that word, ctrl+z takes it back
if (typed.submitted) send(message), message.clear();
```
`suggestions()` can say more about each of them, and `widgets::type()` puts in anything else where the cursor is, like an emoji. See A chat for what's over it.

A shortcut is one line anywhere in the window's code:
```cpp
if (widgets::button("Save") || input::shortcut("Ctrl+S")) save();
if (input::shortcut("/")) core::edit(core::id("Search")); // the / isn't typed there
if (input::shortcut("Ctrl++", true)) zoom_in();           // again and again while it's held
```
It's heard when exactly these keys are pressed, on the key that has the letter or the sign in the user's layout, or on the number pad. While something is typed the text box keeps what it needs, letters and Ctrl+Z for example, and Ctrl+S or F5 still work. Enter, space and the arrows are for the item the keyboard is on, once the ring shows it, and nothing under a dialog or a menu hears of any. They're written like for people, `menu::item("Save", "Ctrl+S")` shows the same text next to an entry. `shortcuts::words` has what's on the keys in another language, `shortcuts::read()` and `written()` turn them into a `t_shortcut` and back.

Widgets go under each other, or in rows, columns and grids. A size is fixed, grows with the room there is or fits what's in the cell, and widgets are as wide as their cell:
```cpp
layout::row({ layout::fit(), layout::grow(), layout::fixed(90.f) },
    [&] { widgets::text("Name"); },
    [&] { widgets::text_box("##name", &name); },
    [&] { widgets::button("Save"); });
layout::grid(140.f, (int)files.size(), [&](int i) { widgets::button(files[i].c_str()); }); // as many columns as fit, at least 140 wide
layout::flow((int)tags.size(), [&](int i) { widgets::button(tags[i].c_str()); });           // one after the other, in as many lines as it takes
const t_vec2 size = layout::measure([&] { card(); }, 300.f);                                // how big it's going to be, without drawing it
```
`layout::grow(2.f, 100.f)` takes two shares and at least 100. `layout::column()` shares the height instead, for a header and a footer with the rest between them. Cells can have rows and columns in them again.

What opens over the window goes with the widget before it, or by its name:
```cpp
if (widgets::button("File")) menu::open("file");
widgets::tooltip("Open and save");                // after the mouse was on the button for a moment
if (menu::begin("file")) {                        // menu::context() instead opens it with a right click on the widget before it, or the menu key
    if (menu::item("Save", "Ctrl+S")) save();
    if (menu::sub("Recent")) { recent_files(); menu::end(); }
    if (menu::item("Delete")) dialog::open("Delete the file?");
    menu::end();
}
if (dialog::confirm("Delete the file?", "There's no way back.", "Delete")) widgets::toast("It's gone"); // dialog::begin() for one with anything in it
```
`widgets::toast()` can be called from any thread (from another one it shows in the app's first window). One about the same thing as one that's there takes its place, `toast("Saving", widgets::toast_info, FLT_MAX, "file")` and then `toast("Saved", widgets::toast_success, 2.f, "file")`. There's also `widgets::progress()`, `spinner()`, `underline_tabs()`, `icon_button()` and `paragraph()`. `examples/widgets/` (`build/celos_widgets`) has all of them.

What isn't needed all the time goes in a row that opens, and only runs while it's open:
```cpp
widgets::fold("Advanced", [&] { widgets::slider_float("Softness", &softness, 0.f, 1.f); });
```

### Its icon, name and version
`celosui_app()` is an `add_executable()` that also knows what the system shows of an app. All of it can be left out:
```cmake
celosui_app(notes main.cpp notes.cpp
    NAME "My notes"
    ID com.example.notes              # what tells it from other apps, it stays the same in all versions
    ICON icon.png                     # 512 x 512, the smaller sizes are made out of it
    ABOUT "Notes that are there at once"
    PUBLISHER "Ada"
    OPENS text/plain text/markdown    # on linux it's offered for these files, see One at a time for how it gets them
    SCHEMES notes                     # and for addresses, notes://all
    CATEGORIES Office                 # where it is in the menus there
    TEST test.cpp)                    # notes_test, the same app with this in place of main.cpp. for ctest, after enable_testing()
```
On Windows the icon, the name and the version are in the `.exe`. Only debug builds open a console, text is UTF-8 also in `main()`'s arguments and for Windows' own functions, and Windows leaves the scaling to CelosUI. On Linux `cmake --install build` puts the app and its icons in place and into the menus, for everyone in `/usr/local`, or with `--prefix ~/.local` for one user. A package made with CPack has the same in it. `platform::app_name`, `app_id` and `app_version` are what's written here.

### A loop of its own
An app can also do by itself what `ui::run()` does:
```cpp
if (!platform::create("My notes", platform::in_the_middle, ui::size))
    return 1;
initialize::fonts(); // the default ones, or add your own (see Fonts and images)
while (platform::poll())
    ui::render(window);
platform::destroy();
initialize::destroy();
```
In a project that has its executable already, `target_link_libraries(app PRIVATE celosui::celosui)` is all it takes.

### Where things are
* `ui/ui.h`: the public namespaces (`platform`, `effects`, `resources`, `animations`, `variables`, ...)
* `ui/types.h`: positions, colors, rectangles and ids (`t_vec2`, `t_color`, `t_rect`, `t_id`)
* `ui/basics.h`: the small functions for them (`lerp()`, `clamp()`, `rgba()`, `hash()`) and for characters
* `ui/sorting.h`: putting many texts or numbers in order the way people do, and finding some of them
* `ui/render/draw_list.h`: what everything is drawn into (`t_drawlist`): `fill_rect()`, `line()`, `circle()`, `text()`, `image()`, paths and triangles of your own
* `ui/resources/typeface.h`: a font at a size (`t_typeface`), and measuring and wrapping text with it
* `ui/old_names.h`: ImGui's names for all of these (`ImVec2`, `ImColor`, `ImLerp()`), for code that was written with them
* `ui/render/`: the window parts (titlebar, tabs, groupboxes, panels, text)
* `ui/core/`: what the widgets are built on (`core.h`): ids, the mouse over items, layout, and the window, scroll areas and popups. `changes.cpp` finds what's different from the last frame, `drawing.cpp` works out what the renderers draw and copy for it
* `ui/accessibility/`: what screen readers are told, reduced motion and high contrast
* `ui/layout/`: rows, columns, grids and measuring
* `ui/markdown/`: reading Markdown and where all of it goes, `ui/widgets/markdown.cpp` draws it
* `ui/code/`: what the words in code are, the languages, what changed between two texts and reading patches. `ui/widgets/diff.cpp` shows all of that
* `ui/widgets/`: our widgets (`celosia::widgets`, `widgets.h`)
* `ui/style/`: style values, themes, accents and animations
* `ui/tools/`: the window `tools::open()` opens
* `ui/win32/` and `ui/glfw/`: the two platform layers (window, device, textures, effects)
* `ui/shaders/`: the effect shaders
* `ui/resources/`: fonts compiled into the binary, drawing their characters, loading images and pictures
* `ui/system/`: picking files, those that are dropped and pasted, the app's name and icon, notifications and the icon next to the clock
* `cmake/`: `celosui_app()`, `celosui_add_shader()` and `celosui_embed_font()`
* `examples/demo/`: the demo, `examples/chat/`: a chat that's made up, `examples/shaders/`: the shader gallery, `examples/custom/`: a look of its own, `examples/widgets/`: menus, dialogs, toasts and the like, `examples/own_widgets/`: widgets made by an app, `examples/windows/`: more than one window, `examples/markdown/`: a Markdown file, `examples/table/`: a table with a million rows, `examples/board/`: cards that are dragged from one column to another, `examples/pictures/`: a folder full of photos, `examples/testing/`: a form and its test
* `tests/` and `benchmark/`
* `external/`: stb_image, the FreeType config, what's changed in GLFW

## Your own look
A theme is one struct: a palette, and what each widget makes of it (`style::t_look` in `ui/style/tokens.h` lists all of it). Copy one, change it and set it, everything eases over:
```cpp
style::themes::t_theme mine = style::themes::dark;
mine.background = t_color(24, 18, 12);
mine.button.fill.hovered = style::tones::accent;
mine.slider.track_height = 8.f; // sizes are in pixels at scale 1
style::themes::set(mine);
```
Colors are tones, made of the theme's own so they follow them: `t_tone(tones::text).alpha(0.25f)`, `t_tone(tones::idle).mix(tones::accent, 0.2f)`, `t_tone(tones::accent).brightness(0.5f)`, or any `t_color`. What reacts to the mouse has an `idle`, a `hovered` and a `held` one.

The sizes all widgets share, the fonts and the icons are part of it too:
```cpp
mine.accent = t_color(255, 176, 64);        // without one it's the color the user picked
mine.sizes.rounding = 8.f;
mine.sizes.gap = 12.f;                      // t_sizes in ui/style/style.h has all of them
mine.fonts.text = { "mono", 15.f };         // a name from Fonts and images, and a size if it isn't the font's own
mine.icons.check = "\u2713";                // a character in place of the shape, mine.fonts.icons is the font it's from
```
A size a theme leaves at its default isn't touched, so what an app sets in `style::general`, `style::frame` and the others itself stays.

How strong the effects are is up to the theme as well, on top of what each widget has:
```cpp
mine.effects.glow = 0.5f;                   // half as strong
mine.effects.glass = 0.f;                   // none: popups, panels and the window hide what's behind them
mine.popup.border = t_color(90, 90, 90);    // a line around the popups, groupboxes can have one too
```
There's `glow`, `glass`, `gradient`, `grain` and `background`, the one that moves. One at 0 isn't drawn at all. `themes::graphite` has none of them: a frame of it is 6 draws instead of 35 draws and shader switches, takes a quarter of the time with a software driver, and the window rests while nothing changes, also when it's in front.

### Themes in files
The same as text, a value a line:
```
# everything that isn't here is the dark theme's. there's light and graphite too
base = dark
accent = #FFB040
text = #FFE8C8
button.fill = accent alpha 0.14
button.fill.hovered = accent alpha 0.3
button.text = accent mix text 0.4
slider.track_height = 8
size.rounding = 8
size.padding = 12 8
font.text = mono 15
icon.check = ✓
# one of the app's shaders behind everything, see Effects
fill.window = plasma
fill.window.speed = 0.3
```
```cpp
style::themes::watch("amber.theme"); // sets it, and again each time the file is saved while the app runs
```
The names are the ones in C++, with `size.`, `font.` and `icon.` for the shared ones (`font.text`, `font.small`, `font.title`, `font.icons`, and `font.bold`, `font.italic`, `font.bold_italic` and `font.code` for Markdown). A color is `#RRGGBB`, `#RRGGBBAA` or, for the widgets, one of the theme's: `accent`, `accent_end`, `on_accent`, `text`, `idle`, `hovered`, `held`, `active`, `panel`, `frame`, `background` and `window`. They can be put together, `0.8 idle + 0.2 text`, and changed after that with `alpha`, `mix` and `brightness`. Without `.idle`, `.hovered` or `.held` a line sets all three.

**Shaders** go on what `style::fills` has: `fill.window`, `fill.panel`, `fill.popup`, `fill.title`, `fill.button`, `fill.tab`, `fill.frame` and `fill.accent`. The lines after one set its parameters, those that aren't there keep their defaults. Where a theme says nothing the app's own stay, and `none` takes them off. So with a few shaders in the app, a theme is a text file that can turn its window into something else, without a compiler.

`themes::load()` reads a file into a theme without setting it and `themes::save()` writes one, `read()` and `write()` do that with text. A mistake leaves the theme as it was and says which line it's on, `watch()` prints that. `examples/custom/amber.theme` is one to start from, and so is what the [tools](#tools) save.

An app that lets its user change more than the accent has `themes::values()`, the names of all of them, and `themes::value(theme, "button.fill")` and `themes::set_value(theme, "button.fill", "accent alpha 0.3")` for one.

For a part of the window or one widget, `style::scoped` changes any value up to the end of the scope:
```cpp
{
    style::scoped red(style::themes::active.button.fill.idle, t_color(150, 40, 30));
    widgets::button("Delete");
}
widgets::disabled off(!connected); // and these can't be used, faded, up to the end of theirs
widgets::button("Send");
```
An app can draw a widget itself. The mouse, the keyboard, the value and the layout stay CelosUI's:
```cpp
style::drawing::toggle = [](const widgets::t_item& item) {
    // item.frame is where it goes, item.amount how far it's on, eased, item.hovered and item.held too
    item.drawlist->rect(item.frame.min, item.frame.max, style::t_tone(style::tones::accent).alpha(0.4f + 0.6f * item.amount));
};
```
That goes for buttons, tabs, checkboxes, toggles, sliders and combos, for all of them or in a scope. `examples/custom/` (`build/celos_custom`) does all of this, and `style::fills` puts shaders on widgets, see Effects.

## A widget of your own
`widgets::custom()` does what all widgets have in common: its place and its label, the mouse, the keyboard with its ring, being disabled, and what screen readers and tests are told. What's left is drawing it:
```cpp
bool lamp(const char* label, bool* on) {
    widgets::t_custom w = widgets::custom(label, {
        .size = { 24.f, 24.f },                    // at scale 1, without the label
        .role = accessibility::e_role::toggle,
        .about = { .state = *on ? accessibility::state_on : 0u },
    });
    if (w.pressed)                                 // clicked, or enter or space
        *on = !*on;
    if (w.visible)
        w.drawlist->fill_circle(w.frame.center(), 10.f * style::scale, w.ease("light", *on ? style::tones::accent : style::tones::idle));
    return w.pressed;
}
```
It works in rows, lists, popups and disabled scopes like the built-in ones.

* **Where:** `w.frame` is the part to draw on, `w.rect` has the label too. A size of 0 is as wide as a combo and as tall as a button, one below 0 goes to that far from the end of the room there is.
* **Reacting:** `w.hovered` and `w.held` go from 0 to 1, eased. `w.ease("name", goal)` eases a number or a color of yours, nothing has to be kept for it. `w.mouse()` is where the mouse is on it. One that follows the mouse while it's held says so with `.flags = core::item_moves`, or a card it's in could be dragged along.
* **Colors:** tones follow the theme and fade when the widget is disabled, `style::tones::accent` or `style::t_tone(style::tones::accent).alpha(0.5f)`. A struct of tones and sizes gives it a look that `style::scoped` can change.
* **A value:** give `.about` what it goes from and to, then `w.slide(&value)` has the mouse, the keyboard and screen readers change it. `slide_up` is for an upright one and `slide_turn` for a knob.
* **Other keys:** `core::focus_key(w.id, keys::del)` is true when the keyboard is on it and one is pressed.
* **Only showing something:** `.shows_only = true`.
* **From right to left:** it's mirrored like the built-in ones. `core::from_left` keeps a part of it as it is, the arc of a knob for example, see From right to left.
* **Shaders:** `effects::draw(w.drawlist, w.frame.min, w.frame.max, shaders::plasma{}, { .rounding = 8.f, .hovered = w.hovered })`.

Sizes you draw with are times `style::scale`. `examples/own_widgets/` (`build/celos_own`) has this lamp, a line of values, a rating with stars and a knob, with their test. What `custom()` is made of is in `core/core.h`, for widgets with more than one part like the color picker.

## The window
Set what you want of these before `ui::run()` opens it:
```cpp
celosia::platform::resizable = true;                         // by its edges, and a double click on the titlebar maximizes it
celosia::style::titlebar::buttons = true;                    // minimize, maximize and close
celosia::platform::min_size = { 600.f, 420.f };              // the user can't make it smaller
celosia::ui::size = { 900.f, 600.f };                        // how large it is, on a screen without scaling
celosia::windows::keep_places();                             // or as large as the user left it, and there, see Settings
```
What isn't said with `celosui_app()` can be set here too, `platform::app_name` (the window's title without it), `app_id` and the icon. That one shows in the taskbar and when switching between windows, in notifications and next to the clock. `platform::set_icon({ logo_png, sizeof(logo_png) })` makes it another one at any time, a PNG that's compiled in (see Fonts and images).

`ui::size` is the window's size, use it to lay out the window and it follows when the user resizes it. Setting it resizes the window. `platform::maximize()`, `fullscreen()`, `minimize()` and `restore()` do what they say, `window_state()` tells which it is, and `close()` ends the loop. Pulling a maximized window down brings its own size back under the mouse. Dropped at the edge of the screen a resizable window fills that half, in a corner a quarter and at the top all of it. A preview shows where before it's let go, `snap` in the theme is how that looks. `platform::snapping = false` turns both off. On Linux most desktops move the window themselves once the user pulls it, GNOME, KDE and Xfce for example, so it snaps there like every other window. Win+arrow works on Windows too, and on Windows 11 the maximize button has the system's layouts (for a button of your own, say where it is in `platform::maximize_button` every frame). Moved to a monitor with another DPI, the window and everything in it is scaled for that one (on Linux X11 has one scale for all of them).

On Windows `platform::on_message` gets every message of the app's windows before CelosUI does, for whatever isn't here, and `platform::native_window()` is the `HWND` of the one it's for:
```cpp
celosia::platform::on_message = [](unsigned int message, uintptr_t w_param, intptr_t l_param, intptr_t& result) {
    return message == WM_DISPLAYCHANGE && look_again(); // true when it's handled
};
```

`-DCELOSUI_WINDOW_TESTS=ON` builds a test that opens a real window and takes the mouse for a few seconds. On Linux another one moves the fingers on a touchpad, of an X server that it starts for that (`xserver-xorg-core` and `xserver-xorg-video-dummy` on Debian/Ubuntu).

### Closing and hiding it
An app that would lose something says so in every frame. Its window stays open then, and it hears that the user wants to close it:
```cpp
if (platform::stay_open(note.changed()))
    dialog::open("Close without saving?");
if (dialog::confirm("Close without saving?", "What you wrote is lost then.", "Close"))
    platform::close();
```
However they do that: with the titlebar's button, in the taskbar, with alt+F4 or by shutting down Windows. Each window of an app has its own answer.

`platform::hide()` takes the window off the screen and out of the taskbar, `show()` brings it back in front of the others, where it was. The app goes on meanwhile. Its UI is still built ten times a second, for whatever it does and for its icon next to the clock, but nothing is drawn. `platform::attention()` has its button in the taskbar stand out until the user looks at it, for something less than a notification.

### More windows
Another one is a call, `platform::poll()` shows it from then on. What draws it is like the function `ui::render()` gets:
```cpp
static void settings() {
    window::begin("settings", { 0, 0 }, ui::size);
    render::background();
    render::titlebar(); // with a close button
    // ...
    window::end();
}

if (widgets::button("Settings")) windows::open("Settings", { 480.f, 360.f }, settings);
```
In there everything about a window is about this one: `ui::size`, the mouse and the keyboard, popups, `platform::maximize()`, and `platform::close()` closes it. The theme, the sizes in `style` and `variables::config` are the app's, for all of its windows, and each has the scale of the monitor it's on. With `{ .own_look = true }` a window has its own theme and sizes, for a preview of another theme for example. It stays above the first window and is minimized along with it, with `{ .apart = true }` it has its own place in the taskbar instead, and `{ .resizable = true }` lets the user pull its edges. Opening one that's there brings it to the front, one that was closed comes back where it was. All of them close with the first one.

Windows go by their title. What follows a `##` in it isn't shown, so a function can draw any number of them:
```cpp
windows::open("Note##" + std::to_string(note->number), { 420.f, 340.f }, [note] {
    variables::title.name = note->title; // another title later on, in the taskbar too
    draw(*note);
});
```
A click or key in one of them shows in all, and a window is only drawn when it looks different than before. One that moves takes nothing from the others: next to five windows at rest it draws as many frames as alone. `examples/windows/` (`build/celos_windows`) has notes that open in a window each, an icon next to the clock and keys for a new one from anywhere.

## What else the system has
### Picking files
A file to open or a place to save to is picked in the system's own window, the one that looks and works like in every other program there. The app goes on meanwhile, and what was picked is there once it was:
```cpp
if (widgets::button("Open..."))
    dialog::open_file("pictures", { .kinds = { { "Pictures", "png jpg jpeg" }, { "Everything", "" } }, .several = true });
for (const std::string& path : dialog::picked("pictures"))
    show(path);

if (widgets::button("Save as..."))
    dialog::save_file("drawing", { .kinds = { { "Drawings", "draw" } }, .name = "flower" });
for (const std::string& path : dialog::picked("drawing"))
    write(path); // flower.draw, the ending is added when the user left it out
```
It goes by a name of yours, so it can be opened from anywhere, also from inside a menu, and each name starts in the folder where it was the last time. `dialog::open_folder()` picks a folder. Paths are UTF-8 like all text, on Windows too: `path_of(path)` in `ui/system/paths.h` is what C++ opens, `utf8_of()` goes the other way, and `read_file(path, &text)` reads all of one. `platform::show_in_folder(path)` shows one in the file manager, for what was just saved, and `platform::open_path(path)` opens it with the program the user has for it. On Linux it's the desktop's portal that shows the window, over D-Bus. That's the one that's there for sandboxed programs as well, and GTK or Qt aren't needed for it.

Where there's no portal, as with many small window managers, or when it doesn't answer, CelosUI's own window comes up in place of it, and the app doesn't notice the difference:

![celosui's own window to pick files in](assets/preview_files.png)

It has the look of the app (`files` in the theme), the folders and drives that the desktop knows, and it reads folders in the background. Typing finds something in the folder or goes to a path, the arrows and enter pick and open, backspace goes up and Ctrl+H shows hidden files. `dialog::own_file_window = true` always takes it, on Windows too, and `dialog::words` has its words for another language. In a test there's no window, `app.pick("pictures", { path })` is the user.

### Files from other programs
A line after any widget, and it takes files: those that are dropped on it, and those that are pasted while the keyboard is on it.
```cpp
widgets::text_area("##message", &message);
for (const widgets::t_file& file : widgets::takes_files())
    attach(file);

if (widgets::button("Choose a picture..."))
    dialog::open_file("picture");
widgets::takes_files({ .endings = resources::pictures::endings, .text = "Only pictures" });
```
While something is dragged over the window, whatever would take it has an outline, and what's under the mouse says so (`drop` in the theme). Everything else tells the other program no. `.anywhere = true` is for the whole window, smaller places in it still go first, and `.folders = true` takes those as well.

A file has a `path`, or its `contents` when it isn't on the computer yet. That's a picture dragged off a website, which arrives as the file it is there with its own name, one that was copied or a screenshot, which are PNGs, and what came with a mail. They're read in the background and come when they're there, so the window doesn't wait for the other program, and one that hangs can't take the app with it. Text goes into the text box like before.

What came can show where it goes along, in a message or a mail:
```cpp
widgets::attachments("Files", &files);        // each has a button that takes it away
widgets::attachments("Files", message.files); // or not, and the index of the one that was clicked comes back
```
![a message with pictures, and the next one with a picture and two files](assets/preview_attachments.png)

Pictures are small ones, others have their name and kind, and they go into as many lines as it takes. Delete takes the one away that the keyboard is on. A list that knows more puts each `widgets::attachment()` into a `layout::flow()` itself: with `.sent = 0.4f` there's a line that says how much of it was sent, `.failed` makes it red, and `.about` is what's under its name. The look is `attachment` in the theme.

A test is the other program: `app.drop("Message", { { path } })`, `app.paste({ .contents = png })`. An app that doesn't use any of it doesn't have it in its executable.

### Pictures
From a file, or one that was dropped or pasted. PNG, JPEG, BMP, and of a GIF the first one:
```cpp
widgets::picture("holiday.jpg", { 320.f, 240.f });

widgets::list("Photos", (int)photos.size(), [&](int i) {
    if (widgets::picture(photos[i], { -FLT_MIN, 135.f }, { .how = widgets::picture_fills, .button = true }))
        open(photos[i]);
}, { .min_width = 180.f }); // as many next to each other as there's room for
```
![a folder full of photos](assets/preview_pictures.jpg)

It's read on other threads and fades in when it's there. Photos are the right way up, however the camera was held. The size is the room it has: it's as large as it goes in there (`picture_fits`), in the middle of it (`picture_inside`) or over all of it, cut off where it's longer (`picture_fills`). A 0 is as much as it needs. Its edge, the place where one is missing and how fast it comes are in the theme (`picture`).

* **Any number of them:** each is made for the size it's shown at. A photo with 12 million pixels takes 0.1 MB as a small picture instead of 48, and it's read in 0.05 s, twice as fast as all of it. A page with 36 of them is there after half a second, and while hundreds are scrolled by, no frame takes longer than about 1 ms. What went by before it was read isn't read anymore. The ones that don't show stay up to `resources::pictures::budget`, 256 MB of textures.
* **Another size:** what's there is drawn larger or smaller while the size changes, and a sharp one takes its place when it stays.
* **Files that change:** `resources::pictures::changed(path)` reads one again, and shows what it was until then.
* **In your own drawing:** `resources::pictures::get(path, size).texture` works with any draw list and in shaders. It says how large the picture is too, and one that's asked for before it's needed is there when it is.
* **In a test** they're there in the first frame.

An app that shows none doesn't have any of this in its executable. `examples/pictures/` (`build/celos_pictures ~/Pictures`) shows a folder and one of its pictures large, in 90 lines.

### Notifications
For what the user should know while they look at something else. The system shows them, its way and only when the user wants that:
```cpp
platform::notify("build", { .title = "The build failed", .text = "3 tests are red", .buttons = { "Show them", "Try again" } });

switch (platform::answered("build")) { // in every frame, it says so once
    case 0: show_tests(); break;
    case 1: build(); break;
}
```
It goes by a name of yours. Another one by that name takes its place, and `platform::take_back("build")` takes it away when it isn't true anymore. A click on the rest of it is `platform::the_notice` and brings the app's window to the front. One on a button leaves the window where it is, `platform::focus()` is for those that need it. `.picture` is a file to show next to the text, one that's `.urgent` stays until the user did something about it, and a `.silent` one makes no sound. They can be sent from any thread, also right before the app ends.

On Linux it goes over D-Bus to whatever shows them on that desktop. Where there's nothing, as with some small window managers, a toast in the window says it instead, without the buttons. On Windows it goes to the notification center. That knows apps by their `app_id`, so its name and icon are written down under `HKEY_CURRENT_USER\Software\Classes\AppUserModelId` and in `%LOCALAPPDATA%\<app_id>\icon.png`, for an uninstaller to take away.

In a test, `app.notice("build")` is what was sent, and `app.click_notice("build", 1)` is the user.

### An icon next to the clock
It's there for as long as it's asked for in every frame, and its menu is written like any other:
```cpp
const bool clicked = platform::tray({ .tip = "42 messages", .keeps_running = true }, [&] {
    if (menu::item("Show")) platform::show();
    if (menu::item("Pause", nullptr, paused)) paused = !paused;
    menu::separator();
    if (menu::item("Quit")) platform::close();
});
if (clicked) platform::show();
```
The system draws the menu, so it looks like those of the other icons there, and gets to know only what changed. The bars of small Linux window managers, i3's, polybar or tint2, only have a place for the icon. There the menu and the tip are drawn by CelosUI, in the look of the app. It's the app's icon, or one of your own with `.icon`: a `platform::t_icon` that stays where it is, another one shows as soon as it's given. `.keeps_running` makes the user closing the window only hide it. The app then ends with `platform::close()` in the menu, or when Windows shuts down.

Some desktops open the menu with the left mouse button too, so what a click does should be in it. And some have no place for icons, GNOME without an extension for example: `platform::has_tray()` says whether it shows, and closing the window closes it as usual there. In a test, `app.tray()` has the icon and what's in the menu, and `app.click_tray()`, `app.pick_in_tray("Quit")` and `app.close()` are the user.

### Keys that work anywhere
Also while another program is in front, or the window is hidden:
```cpp
if (platform::hotkey("Ctrl+Alt+N", "New note")) new_note();
```
They're the app's for as long as they're asked for in every frame, and no other program hears of them. What a window does about them may bring it to the front, with `platform::show()` or by opening another one. `platform::hotkey(keys).works` is false when another program has them already, so let the user pick others:
```cpp
if (widgets::shortcut("New note, from anywhere", &keys)) save_settings(); // a std::string, "Ctrl+Alt+N"
```
A click there, and the next keys that are pressed are the ones. Backspace is for none, escape leaves them as they were. With `{ .plain = true }` it also takes a letter on its own, for the app's own `input::shortcut(keys)`.

In a Wayland session the desktop gives such keys away: KDE Plasma 6, GNOME since version 48 and Hyprland do, and may ask the user first. An app is known there by its `app_id`, which is what its `.desktop` file is called. Elsewhere they only work while a window that uses X11 is in front, like the app's own, and `.works` is false. In a test, `app.hotkey("Ctrl+Alt+N")` is the user.

### One at a time
When the user starts the app while it runs already, or opens a file with it, the window that's there comes to the front and gets the file:
```cpp
if (platform::runs_already()) // first of all in main(), once it's clear which app it is: celosui_app() knows, or platform::app_id = "com.example.celos"
    return 0;
```
```cpp
for (const std::string& path : platform::started_with()) open(path); // in every frame
```
`started_with()` has what the first one was started with too, so this is the only place for it. Files come by their whole path, whatever folder it was started in, and everything else the way it was given, UTF-8 on Windows too. That's also how a link gets to an app: when `celos://invite/42` is the app's, a click on it in a browser or a mail starts the app with it. The installer tells the system so: on Linux `SCHEMES celos` in `celosui_app()` does it, on Windows it's under `HKEY_CURRENT_USER\Software\Classes\celos`.

A window that's hidden is shown, and one that's minimized comes back. `platform::started_again()` is for an app that wants to open another window then. Each user has their own, and one that hangs doesn't keep them from starting another. In a test, `app.start_again({ path })` is the user.

### Settings
A line for each, and it's there again the next time the app starts:
```cpp
static float volume = 0.5f; // until the user sets it
static std::vector<std::string> recent;

// in main(), before ui::run()
variables::keep("volume", &volume);
variables::keep("recent files", &recent);
variables::keep("accent", &style::general::main_color);
windows::keep_places(); // where the windows are
```
There's nothing to do when one of them changes. They're compared after every frame, 300 in about a microsecond, and about a second after the last change another thread writes the file, all of it or nothing. What's like it was at first isn't in there, so the next version of the app can start with something else. `variables::reset("volume")` makes it that again, or all of them without a name.

Bools, numbers, enums, texts, `t_vec2`, colors and lists of them are written as they are. Something of your own needs a `==` and two functions:
```cpp
variables::keep("curve", &curve, write_curve, read_curve); // std::string (const t_curve&), bool (std::string_view, t_curve*)
```
`variables::keep_config()` keeps everything in `variables::config`. The file is text, a line like `volume = 0.3` for each, in `~/.config/<app_id>/settings.txt` on Linux and `%APPDATA%\<app_id>\settings.txt` on Windows. What's written there by hand stays, and so does what only another version of the app knows. Anyone who sees the file can read it, so nothing secret belongs in there.

With `windows::keep_places()` the windows are where they were and as large, maximized if they were, the ones of `windows::open()` too. One that was on a screen that's gone opens on another one.

`platform::own_folder(platform::for_files)` is where an app's own files go on each system, and there's one for what it can make again, `platform::for_cache`. `platform::portable_folder = "data"` has all of it next to the program, for an app that's carried around. In a test nothing is written: `app.settings()` is what would be in the file, and `app.settings("volume = 0.3")` what's in it when the app starts.

## More than one UI
The globals belong to one UI. For another that shares nothing with it but the window, fonts, images and shaders, a test that shouldn't affect the next one for example, keep a `ui::t_state`:
```cpp
ui::t_state other;
{
    ui::within in(other); // scale, theme, input, variables::config, open popups and what's typed are this one's now
    ui::begin();
    ...
    ui::end();
} // and the first one's again
```
Do it between frames. A new one starts with the dark theme, at the scale of the one before. All of them draw into the same window.

Something your own widgets remember in a `static` can go along, for each UI and each of an app's windows: `static const ui::t_kept kept(first, second);` after them, or `kept(ui::of_app, first, second)` for what the app's windows share (`of_look` for what belongs to the theme).

## Fonts and images
Fonts are compiled into the executable, nothing is loaded from disk. `initialize::fonts()` adds the default ones:

| name | font | size |
|---|---|---|
| `default`, `default_smaller` | Poppins | 16, 14 |
| `title` | Poppins Bold | 24 |
| `bold`, `bold_italic` | Poppins Bold | 16 |
| `italic` | Poppins Italic | 16 |
| `mono` | JetBrains Mono | 14 |

`resources::fonts::get(name)` looks one up, `get(name, size)` has the same font in any other size. Sizes are the height of a line in pixels at 96 DPI and follow `style::scale`. A font of your own takes a line of CMake and one of C++:
```cmake
celosui_embed_font(app inter fonts/Inter-Regular.ttf)
```
```cpp
#include <celosui_fonts/inter.h>
using namespace celosia::resources;

fonts::add("heading", { font_data::inter, font_data::inter_size, 20.f });
fonts::add("default", { font_data::inter, font_data::inter_size, 16.f }); // everything in the ui is in Inter now
```
They can be added at any time. The settings after the size are the hinting, `.bold`, `.italic` and `.pixelated`. An app that adds its own instead of calling `initialize::fonts()` only has those in its executable, the default ones take 1.8 MB.

Characters a font doesn't have come from the fallbacks, `fonts::add_fallback()`, as big as the text around them. The default ones are parts of Noto Sans, Noto Sans Math, Noto Sans Symbols 2 and Noto Emoji (in the text's color). Chinese, Japanese and Korean need 4.5 to 8 MB each, so they're a setting: `-DCELOSUI_CJK="JP;KR"` downloads and compiles in Noto Sans for the ones it lists, `JP`, `KR`, `SC` and `TC` (simplified and traditional Chinese). The first one decides how a character more than one has is written. With Visual Studio, add a font with `fonts::add_fallback()` for them. On Windows, what none of these has comes from the system's own fonts, drawn by Windows (DirectWrite).

Text from right to left and scripts whose letters join or change with the ones around them (Arabic, Hebrew, Hindi, Thai) are a setting too: `-DCELOSUI_SCRIPTS="Arabic;Hebrew;Devanagari"` compiles in [HarfBuzz](https://harfbuzz.github.io) and [SheenBidi](https://github.com/Tehreer/SheenBidi), 700 KB together, and Noto Sans for the scripts it lists, 15 to 190 KB each. The others are Bengali, Gurmukhi, Gujarati, Tamil, Telugu, Kannada, Malayalam, Sinhala, Thai, Lao, Myanmar and Khmer. `System` is without a font, Windows draws those words with its own then. Nothing changes in the code: every text goes by its first letter, wrapped lines and text boxes start at the right when that's where the text does, and the cursor, the mouse and the selection follow it. The whole UI can go from right to left too, see the next chapter. What's shown is only shaped once, so it costs a frame no more than other text.

Lines break where [Unicode](https://www.unicode.org/reports/tr14/) says: after spaces, hyphens and slashes and between Chinese and Japanese characters, but not before a full stop or a closing bracket, and `3.14`, `n/a` and `c++` stay whole. A zero width space (U+200B) in a text is another place for it, a word joiner (U+2060) keeps two characters together. Thai, Lao, Khmer and Burmese don't have spaces between their words, so `Thai`, `Lao`, `Khmer` and `Myanmar` in `CELOSUI_SCRIPTS` compile in a list of these too, 65 to 200 KB each. Next to texts whose words were marked by hand 86 of 100 breaks are right in Thai, 96 in Khmer and 87 in Burmese, with [ICU](https://icu.unicode.org)'s larger lists it's 83, 92 and 82. In a text box Ctrl and the arrow keys and a double click go by these words too.

Emoji can be in color instead, with families, flags and skin tones put together:
```cpp
celosia::resources::fonts::use_emoji(); // the ones Windows has
```
`-DCELOSUI_COLOR_EMOJI=ON` compiles in [Twemoji](https://github.com/mozilla/twemoji-colr) for every system, 1.4 MB. Its pictures are licensed under CC-BY 4.0, so an app with them has to credit it. `use_emoji(data, size)` takes a font of your own with color layers (COLR version 0). An emoji that's also a text character, like ❤, is in color with a variation selector after it (U+FE0F), which is what emoji keyboards type.

A character is drawn into the fonts' texture the first time it shows, and the texture grows when it's full.

The files in `assets/` are in the repository as `ui/resources/font_data/` and `examples/demo/image_data.cpp`, but for the fonts and word lists in `assets/scripts/`, which CMake compiles in with `CELOSUI_SCRIPTS`. After changing one, write those again with `cmake -P ui/resources/embed_resources.cmake`. The word lists are made out of ICU's by `assets/scripts/words.py`.

Images are PNGs, decoded with [stb_image](https://github.com/nothings/stb) (`external/stb/`, built for PNG only and without file access) by `resources::images::add(name, data, size)` on another thread. Added before `platform::create()`, they're decoded while the window is made. `widgets::image(name, size, rounding)` draws one as an item, `resources::images::get(name).texture` works with any draw list's `AddImage()`. `platform::create_texture()` makes one from pixels, `update_texture()` changes a part of it, for a video or a live picture. `platform::create_mask()` makes a white one from its alpha only, a quarter of the size, for shapes that get their color when they're drawn. None of them wait for the graphics card, and an image can be replaced or destroyed in the frame that draws it.

For pixels that take a while, from a file in another format for example, give it a function. It runs on another thread, so it should only use what it brings along:
```cpp
t_texture cover = platform::create_texture(width, height, [file] { return my_decoder(file); }); // a std::vector<unsigned char>, 4 bytes per pixel
```

When the graphics device is lost while the app runs (the driver was updated or restarted), the next frame makes it again with everything that was on it, and a texture keeps its `t_texture`. `platform::create_texture()` keeps a copy of the pixels for that, or calls the function again. For big ones pass `keep` as false and fill them again in `platform::on_device_restored`. `platform::lose_device("trying it")` shows what an app does then.

Text goes through `render::text` (`ui/render/text.cpp`): `size()` measures it with the width rounded up to whole pixels, `draw()` puts it in any draw list in any font, `draw_aligned()` places it in a box and cuts it off where it doesn't fit, and `label_end()` is where a label's shown part ends (what's after "##" only makes its id). `widgets::text()` is a line of text as an item.

`widgets::list()` is for many rows of anything. It only builds the ones that show, so 100,000 cost the same as 20:
```cpp
widgets::list("Messages", (int)messages.size(), [&](int i) {
    widgets::text(messages[i].author.c_str());
    widgets::text(messages[i].text.c_str());
}, { .follow = true }); // at the end it stays there when messages are added
```
It scrolls with the groupbox or `scroll_area` it's in. Rows can have different heights and change them. With `.min_width` there are several next to each other, as many as there's room for, like in a `layout::grid()`. The keyboard goes through all of them. A row out of view isn't built, so nothing an app has to do every frame belongs in one.

Widgets go on surfaces (`ui/core/surfaces.cpp`): `window::begin()` is the window the UI fills, `scroll_area::begin()` a region in it that scrolls smoothly when its content doesn't fit, and `popup::begin()` a frosted popup under an anchor (above it when there's no room below), sized to what's in it. A click away from a popup or escape closes it. Items are clipped half a surface's padding in from its sides, the popup's frosted glass goes all the way to its edges. Underneath is `celosia::core` (`ui/core/core.h`): `core::id()` hashes a label with the ids pushed in the surface, `core::layout()` takes an item's room at the cursor and moves it to the next line (`core::same_line()` keeps it on this one), `core::add()` says whether the item can be seen and `core::button()` whether it's hovered, held or was clicked. The layout follows the rules ImGui's did, so items are on the same pixels they were when ImGui laid them out.

The wheel scrolls what's under the mouse, and stays with it for as long as it turns, also when another area comes by there. Its steps are eased. On a touchpad everything goes along with the fingers instead, and on by itself when they're lifted while they move, on Windows and Linux. `style::general::scroll_multiplier` is how far a notch goes, `scroll_speed` how fast that is and `scroll_friction` how soon a push ends. For a widget of your own, `input::wheel()` has all of it in notches, small parts of one from a touchpad, and `input::wheel_is_exact()` says that it's meant to go there at once.

## Dragging
One line after a widget lets it be dragged, and one after another widget takes what's dropped on it:
```cpp
widgets::button(song.name.c_str());
widgets::drags(song.id); // what arrives there

widgets::button("Favorites");
if (const auto id = widgets::takes<t_song_id>())
    favorites.push_back(*id);
```
Anything can be what arrives. Its type says where it can go, so an album doesn't end up between the songs.

![a card on its way from one column to another, a line shows where it goes](assets/preview_board.png)

* **Next to the mouse** is the widget itself, the way it looks right then and with its shaders, and it's faint at its place. A label can be there instead, `widgets::drags(song.id, "One song")`, or any widgets: `widgets::drags(picked, [] { widgets::text("3 songs"); })`.
* **Where it goes:** `widgets::takes_between` is over or under a widget, and `takes_beside` to the left or to the right of it. A line shows where, and `.after` of what arrives says which it was. `takes_inside` is anywhere in a `scroll_area`, a popup or the window. Of several places under the mouse it's the smallest. One with a text, `takes<t_song_id>(widgets::takes_inside, "Put it here")`, has an outline as soon as something for it is on its way.
* **On its way** an area scrolls while something is held at its edge, and escape or a right click ends it. `widgets::dragged<t_song_id>()` is what's on its way, `.copy` says that ctrl was held in the end. Sliders, texts, scrollbars and the like in a card that can be dragged keep the mouse for themselves.

A list that gets the rows themselves lets the user put them in another order:
```cpp
if (widgets::list("Songs", &songs, [](t_song& song) { widgets::text(song.name.c_str()); }))
    save(songs); // it's another one now
```
Alt and the arrows move the row the keyboard is in, and a screen reader hears where it went. What's open or typed into in a row goes along with it. With `.shares = true` rows go from one list to another as well, and the list takes what `widgets::drags()` has of that type. `examples/board/` (`build/celos_board`) has columns with cards, made of that.

Not everybody can drag something with a mouse, so what `takes()` does for a widget should be in a menu too.

In a test `app.drag("Song 1", "Favorites")` is the user, or `app.drag("Song 1", "Song 4", { 0.5f, 0.9f })` for its lower end. The look is `drop` in the theme. An app that doesn't use any of it doesn't have it in its executable.

## Tables
Rows of anything with a name on top of each column. A column is that name and what a row has there, a member of the app's own struct or a function:
```cpp
static widgets::t_picked_rows picked;
const widgets::t_table_result table = widgets::table("Files", files, {
    { "Name", &t_file::name },
    { "Size", [](const t_file& file) { return size_text(file.size); }, { .by = &t_file::size, .align = 1.f } }, // sorted by the number
    { "Star", [](t_file& file) { widgets::toggle("##star", &file.star); }, { .by = &t_file::star } },
}, { .picked = &picked, .find = search });
if (table.opened >= 0) // a double click, or enter
    open(files[table.opened]);
```
![a table of files that were found, the newest first, with some of them picked](assets/preview_table.png)

* **What's in a column:** texts, numbers, a bool as a check mark, `widgets::t_table_text` for a text with a color or an icon of its own, or widgets, when the function returns nothing and adds them. Numbers go to the right by themselves. `.width` takes `layout::fixed()`, `grow()` or `fit()`.
* **Picking:** `.picked` is the address of an `int` for one row, or of a `widgets::t_picked_rows` for as many as the user likes: with ctrl, shift, ctrl+A or by going over them with the mouse held. The arrows, page up and down, home and end go through the rows, ctrl+C copies the picked ones the way spreadsheets take them, and a `menu::context()` after the table is about the row that was clicked.
* **Sorting:** a click on a column's name sorts by it, another one turns that around and a third puts the rows back the way the app has them. Those that are the same stay in the order of the time before. Texts go the way people sort them, "file 2" comes before "file 10" and É is next to E.
* **Finding:** `.find` leaves the rows that have all of its words in them, in any column. "muller" finds "Müller". While the user types it the arrows and enter go through what's found.
* **The columns are the user's:** wider at their edges, somewhere else when they're dragged by their name, and hidden with a right click. With `variables::keep("columns", &columns)` and `.columns = &columns` they're like that the next time, too.
* **Rows that change:** they can be others in every frame. With `{ .key = true }` at a column that's different in each row, a path or a number of its own, what's picked stays picked when the rows go somewhere else, what the user looks at stays where it is, and only the rows that come or change are sorted in. In a million of them that takes a frame 1 to 5 ms. A table looks for what changed by itself, with many thousands that can take a while. Another `.version` says so right away.
* **Many rows:** only the ones that show are asked for. While a million of them scroll by, a frame takes 0.1 ms to build, and they're sorted in 25 to 150 ms by another thread. An app with a database sorts by itself: `.order` says what the user wants, and `widgets::table("Files", count, ...)` only gives its functions the number of a row.

`examples/table/` (`build/celos_table`) has a million files to try all of this with.

## Markdown
For messages, help texts and change logs. One call shows all of it, as wide as there's room and as tall as it gets:
```cpp
widgets::markdown("Answer", answer, { .growing = !done });
```
![an answer with a list, code, a table and tasks](assets/preview_markdown.png)

It's read by the rules of [CommonMark](https://spec.commonmark.org), with GitHub's tables, tasks, crossed out text and links without brackets. HTML isn't made into anything, it shows the way it's written.

* **Growing:** the text can be another one in every frame. When there's more of it only that is read and laid out, so an answer of 150 KB that gets six letters longer with every frame takes 13 microseconds of it, like a short one. With `.growing` what isn't finished yet looks the way it's going to, `some **bo` is bold already and a link's address doesn't show, so nothing jumps once the rest is there.
* **Code** has its words in colors when it says what it's written in (```` ```cpp ````), see Code and what changed.
* **Selecting:** with the mouse, words with a double click, paragraphs with a third one, and all of it with Ctrl+A. The copy has the bullets and numbers. A right click opens a menu with that and the link's address, `menu::context()` after `markdown()` one of your own instead, which has `widgets::selected_text()` to go by. Code has a button that copies it.
* **Links** into the web and mail addresses open by themselves, `#from-right-to-left` scrolls to the heading. The one that was clicked is returned, for everything else a link can mean to an app, and `.opens_links = false` leaves all of them to it. `platform::open_link()` opens one from somewhere else. It takes nothing but web and mail addresses, a text can come from anybody.
* **Pictures:** `![a chart](chart)` is what `resources::images::add("chart", ...)` has. With `.pictures = resources::pictures::in(folder)` the others are files in that folder. One that isn't there is a link with its description. Nothing is loaded from the web unless the app does it.
* **Its look** is in the theme, `mine.markdown` has the colors and sizes and `mine.fonts` a `bold`, an `italic`, a `bold_italic` and a `code`. An app with a font of its own replaces `"bold"`, `"italic"` and `"bold_italic"` along with `"default"`. If they aren't there, they're made out of the text's font.
* **Screen readers** are told what's a heading, a link, a task or a table.

It works in a `widgets::list()`, a thousand answers cost what the two that show do. `examples/markdown/` (`build/celos_markdown README.md`) shows a file and follows it while it's edited. `markdown::t_document` (`ui/markdown/markdown.h`) only reads a text, to show it in another way.

## Code and what changed
```cpp
widgets::code("main.cpp", text, { .numbers = true }); // the name of the file says what it's written in
widgets::diff("src/main.cpp", before, after);         // the lines that are gone and new, and the words in them that are others
widgets::patch("Changes", patch);                     // the same for what git diff prints, each file has a card
```
They can be selected and copied like Markdown, without the numbers and signs, and readers are told what was added and what was removed.

* **Languages:** 69 of them, found by their name (`.language = "python"`) or by what a file ends with. One that's missing takes a few lines with its keywords, `code::add()` in `ui/code/code.h`. It's not a compiler, it goes by words, quotes and comments. That's enough for the colors, and it reads about 200 MB in a second.
* **What didn't change** is folded away but for three lines around each change, a click shows it. `.around` says how many, -1 shows all of it.
* **Long ones** are cut after `.max_lines`, with a row under them that shows the rest.
* **A line with a mistake in it** stands out in red, `.marked` is its number.
* **While it's written:** with `.growing` what isn't in the second text yet doesn't count as gone.
* **Its look** is in the theme, `mine.code` has the colors of the words and `mine.diff` the ones of the lines.

It's all worked out once. Two files with 1,300 lines take 0.2 ms to compare, a frame with a diff of 1,000 lines 0.04 ms, and one with a patch of 144 files and 25,000 lines 0.25 ms. `code::read()`, `code::compare()` and `code::read_patch()` do it without showing it.

## A chat
What's written in one is a `widgets::markdown()`. This is for what's done in between, and for what has to be asked first:
```cpp
widgets::fold("Ran the tests", { .state = widgets::fold_done, .about = "ctest", .value = "12 s" }, [&] { widgets::code("##output", output); });

switch (widgets::ask("Change main.cpp?", { "Allow", "Always allow", "Deny" }, [&] { widgets::diff("main.cpp", before, after); })) {
    case 0: change(); break;
    case 1: change(), always = true; break;
    case 2: leave_it(); break; // -1 until there's an answer
}
```
![a question with what it would change, under the rows with what was done](assets/preview_chat.png)

* **Rows that open** show how far it is: `fold_busy` has a spinner in front, `fold_done` a check mark and `fold_failed` a cross. `.icon` puts a character of your own there. What's in one that's opened scrolls into view, and `.is_open` lets the app open and close it.
* **Questions** can't be answered in their first half second (`mine.ask.wait`), so a click that was meant for something else doesn't allow anything. Screen readers say when one comes up.
* **Cards:** `widgets::card()` puts anything on one. In a `layout::fit()` it's as wide as what's in it, like the user's messages: `layout::row({ layout::grow(), layout::fit(0.f, 520.f) }, [] {}, [&] { widgets::card([&] { widgets::markdown("##text", text); }); });`
* **All of the messages** go in a `widgets::list()` with `.follow`, which stays at its end while there's more. Only the ones that show are built: a chat with 10,000 messages takes a frame 0.03 ms, as much as one with 4.
* **The box for the next one** is a `text_area()` that gets taller with its text, with a list of commands over it, see Using it.
* **Files** that are dropped, pasted or picked go along with a message, see Files from other programs.

`examples/chat/` (`build/celos_chat`) is a whole one to start from. The other side of it is made up, so it needs no network: `conversation.cpp` says what comes back, and is what to replace. When an answer comes in on another thread, `ui::wake()` shows what's new of it.

## From right to left
For Arabic, Hebrew and other languages that are read from the right, one setting lays out the whole UI from there:
```cpp
ui::right_to_left = true; // at any time, from the next frame on
```
![a window in Hebrew and Arabic](assets/preview_right_to_left.png)

Nothing else changes in the code. An app draws its UI as if it began at the left, with its positions and `same_line()` as before, and CelosUI mirrors the finished frame. So everything follows: rows and grids, scrollbars, menus, the titlebar and its buttons, the arrow keys, what screen readers are told, and widgets of an app's own. It costs a frame nothing that can be measured. The demo has a switch for it in its Appearance tab. The letters for it come with `CELOSUI_SCRIPTS`, see above.

What's read stays readable: texts, icons, pictures and check marks aren't mirrored. A text goes by its first letter, a number, a password or an empty text box begins at the right. A sentence that happens to begin with a name in Latin letters does too with `"\u200F"` in front of it, a character that isn't shown.

What should stay as it is, a chart or code for example, is drawn in a scope. Widgets in it begin at the left as well, with everything that opens from them:
```cpp
{
    const core::from_left chart; // the room from the cursor on, or from_left chart(min.x, max.x)
    draw_chart();
}
```
For everything beyond that `core::mirrored()` says whether what's being drawn will be:
* **Arrows:** an icon that points on or back is another character then, `core::mirrored() ? "←" : "→"`. `core::arrow(keys::left)` is the key that goes back, `core::focus_key()` knows by itself.
* **Shaders** aren't mirrored, they fill the mirrored shape. One that begins at a side has `right_to_left` for it, see "A shader of your own".
* **The window:** `input::mouse_pos()` and all positions are the UI's, from the right. `core::in_window()` turns one into where that is in the window, for a call of the system's, `core::from_window()` turns it back.

## Effects
Shader effects that draw into any draw list, in `celosia::effects` (`ui/ui.h`). Each shader is written once in HLSL and compiled for both D3D11 and Vulkan.
* `gradient`: two color gradient with exact rounded corners, optionally sliding back and forth (groupbox titles)
* `glow`: soft glow around an item (the active tab, hovered buttons)
* `blur`: frosted glass, blurs what was drawn before it and tints it (the combo and color picker popups, and the panels with the shader background). `style::window::glass_blur` is its radius there
* `background`: blobs of color drifting over a base color, the window background when `style::window::background` is `shader`
* `noise`: film grain that lightens and darkens pixels at random, static or changing 24 times a second. `style::window::noise` sets how strong it is over the window background, the panels and the combo popup (0 turns it off)

A theme can turn each of them down or off, see Your own look.

### A shader of your own
One file that says what color a pixel is:
```hlsl
// shaders/plasma.hlsl
#include "effect.hlsli"

parameter(color, color_a, accent)     // type, name, default
parameter(color, color_b, background)
parameter(float, speed, 0.5)

float4 effect_main(float2 uv, float2 pixel) // uv is 0 to 1 across the shape, pixel counts from its top left corner
{
    float wave = sin(uv.x * 6.0 + time * speed) * sin(uv.y * 4.0 - time * speed);
    return lerp(color_a, color_b, wave * 0.5 + 0.5);
}
```
one line of CMake, which takes several files too, or in Visual Studio the file added to the project:
```cmake
celosui_add_shader(app shaders/plasma.hlsl)
```
and it can be drawn, or fill the widgets:
```cpp
#include <shaders/plasma.h> // made from the file while building, a struct with its parameters

effects::draw(core::drawlist(), min, max, shaders::plasma{ .speed = 2.f }, { .rounding = 8.f });

style::fills::button = shaders::plasma{};                          // every button
{
    style::scoped look(style::fills::button, shaders::plasma{ .color_a = t_color(255, 96, 96) });
    widgets::button("Delete");                                     // only the ones in this scope
}
```
Rounded corners, smooth edges, clipping, banding and fading along with a tab are taken care of. `style::fills` has `window`, `panel`, `popup`, `title`, `button`, `tab`, `frame` and `accent` (what's filled in the accent: a toggle that's on, a slider up to its knob, the picked segment). `render::background()` draws `window`. `style::scoped` works with any other value in `style` too. A theme can bring its own, `my_theme.fills.button = shaders::plasma{}` or a line [in its file](#themes-in-files).

**Parameters** are `float`, `float2`, `float4`, `int`, `bool`, `color`, `image` and `pixels`, a size at scale 1 that arrives as big as the display needs it. A color's default is `float4(red, green, blue, alpha)` or one of the theme's: `accent`, `accent_end`, `background`, `panel` or `text`. Those follow the theme when it changes, in C++ they're `effects::theme::accent` and so on. `own` is what a widget has without the shader, eased when the mouse is on it. With a `parameter(color, surface, own)` to start from, a button that's red in one place stays red under a shader for all buttons. An app says which one it is for what it draws itself, `{ .rounding = 8.f, .color = t_color(200, 60, 45) }`. Files it includes are found by themselves, from the folder the shader is in, and can have parameters too. A mistake in one stops the build and says the line it's on.

For settings and files they have names, and values that are text:
```cpp
effects::t_fill fill = shaders::plasma{};
effects::set_value(fill, "speed", "2"); // false when there's no such parameter or it can't be that
effects::value(fill, "color_a");        // "accent", one of its own is "#3CAAAA"
effects::as_code(fill);                 // "shaders::plasma{ .speed = 2.f }"
```

**What every shader has:**
| | |
|---|---|
| `time` | seconds, stands still while the window isn't focused. `.fps` is how often a second it goes on, 0 is in every frame. What moves slowly looks the same with 30, and the window rests in between |
| `mouse` | where the mouse is, like `uv`. `(-10, -10)` while it isn't over the window |
| `hovered`, `held` | 0 to 1 and eased, when it fills a widget |
| `size`, `rounding`, `scale` | of the shape in pixels, of its corners, of the UI on this display |
| `from_edge` | how many pixels it's from the shape's edge, negative inside of it |
| `right_to_left` | 1 in a UI that goes from right to left. The shader isn't mirrored then, `lerp(uv.x, 1.0 - uv.x, right_to_left)` is for one that begins at a side |
| `image(uv)` | the picture it's given: `shaders::ripple{ .image = resources::images::get("test").texture }` |
| `behind(uv)` | what's drawn under it. `.reach` is how far past its edges it looks, less is cheaper |
| `rounded_rect_distance()`, `coverage()`, `dither()` | see `ui/shaders/effect.hlsli` |

Pictures can have names: `parameter(image, photo, none)` is `.photo` in C++ and read with `photo(uv)`. A shader has up to two, or one and `behind()`. What it returns is blended by its alpha, except with `behind()`, where it takes the place of what's there. One that uses `time` keeps the window drawing while it shows, the others don't, and a line like `parameter(float, fps, 30)` says how often.

**Around its shape:** with a parameter called `outside` a shader draws that far past its shape too, for a glow, a shadow or a ring. A widget filled with one leaves out its own border and glow. It may leave the panel it's in, but not where the panel cuts off the shape itself, like one that's scrolled halfway out.
```hlsl
parameter(color, light, accent)
parameter(pixels, outside, 12)

float4 effect_main(float2 uv, float2 pixel)
{
    return float4(light.rgb, exp(-4.0 * abs(from_edge) / outside)); // brightest right at the edge
}
```

**On text and everything else:** text takes a shader where it takes a color. What's drawn between `effects::begin()` and `effects::end()` does too, icons, circles or lines, and keeps its own shape:
```cpp
render::text::draw(core::drawlist(), pos, shaders::plasma{}, "Welcome");

effects::begin(core::drawlist(), center - half, center + half, shaders::plasma{}); // it spreads over the rect
core::drawlist()->circle(center, radius, t_color(255, 255, 255), 6.f);
effects::end(core::drawlist());
```

**Debug builds reload it.** Save the file, or one it includes, while the app runs and the window shows the change. That goes for its parameters too, a new one or another default doesn't need a build, F12 has them all [to try out](#tools). Only the struct in C++ gets them with the next one. A mistake shows in the window with the line it's in, and the last version that worked stays. Release builds have nothing of this in them, and `-DCELOSUI_SHADER_RELOAD=OFF` turns it off for debug builds.

`examples/shaders/` (`build/celos_shaders`) is a gallery to start from: light curtains as the background, buttons lit up by the mouse, one with a light running around it, stripes, a grid of dots, a light that slides over text, a picture under water, a glass lens and a picture pressed into glass. `celosui_benchmark --shaders` lists what each shader costs the GPU.

The built-in ones in `ui/shaders/` bring their own `main()` and share one set of constants (`effects::t_constants`), `celosui_add_shader(app file.hlsl OWN_MAIN)` takes such a file. In `cUI.vcxproj` it says what it uses, `<Uses>0</Uses>` or `<Uses>uses_backdrop</Uses>`.

`style::window::background` picks between the OS blurring the desktop behind the window (`blur`, Windows and KDE Plasma) and the shader background (`shader`, the default where the OS can't blur). The shader background also makes rounded window corners work (`style::general::rounding_window`). With KWin's blur the blurred area follows the rounding too. The blur effect only sees what the UI itself drew, not the desktop behind the window. How strongly the OS blurs is up to the OS, `style::window::glass_opacity` sets how much the window's background and panels cover it (1 is the theme's own alpha).

`style::limits` sets how far the values a user can change may go: how grey and how dark the main color, how little and how much glass blur, how little glass opacity and how much noise. Past those the window stops working: a black or grey accent hides the groupbox titles, checkmarks and logo, bare glass loses the text against a bright desktop (or a dark one with the light theme), and too little blur shows the text behind a popup through its own. `style::keep_in_limits()` (called by `style::apply()` every frame) brings the values back into them whatever set them, and keeps the main color opaque. `widgets::color_edit()` and `color_picker()` take a saturation and value minimum, their square then only spans the colors above them.

`style::presets` has the choices a user picks from first, all inside the limits: `accents` (`widgets::swatches()` shows them as a row of round swatches) and `glass` (blur and opacity together, `presets::set_glass()` sets one and `presets::glass_current()` says which one the window is on, -1 once the sliders moved it off them; the demo shows them with `widgets::segmented()`, a row of choices in one frame). `noise` is how strong the film grain is when it's on, the demo switches it with `widgets::toggle()`.
What the user picks is `style::general::main_color`, what's drawn is `style::general::accent`: the same color, mixed towards white or black where it would blend into the theme's background (`style::limits::accent_contrast_min`, worked out by `style::themes::readable()`), so a yellow turns olive on the light theme and a deep blue lighter on the dark one. The groupbox title text is dark or white, whichever stands out more from the title bar. With the OS blur a theme's `glass_floor` is the least of the desktop its glass covers (`style::window::glass_cover()` goes from it up to 1 as `glass_opacity` does), the light theme's keeps it light over a dark desktop.

Debug builds log items that share an id, which get in each other's way (`core::repeated_id()`). They also report graphics API misuse: on Windows the D3D11 debug layer's messages are printed to the console (needs the "Graphics Tools" optional Windows feature), and for Vulkan run with `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation` (the `vulkan-validationlayers` package on Linux). With `VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT` next to it that also finds what the GPU does in the wrong order. The tests fail when there's a message.

## Accessibility
Screen readers can read the UI and use it: Narrator and NVDA on Windows (UI Automation) and Orca on Linux (AT-SPI). The widgets describe themselves: what they are, their name, value and state. That only happens once something asks for it. A widget without a label of its own is named after the text before it, or like this:
```cpp
widgets::text_box("##query", &query);
accessibility::name("Search");
accessibility::announce("3 files found"); // read out loud, toasts are by themselves
```
What an app draws itself has to describe itself too, see `ui/accessibility/accessibility.h`. A long `widgets::list()` only has the rows that are built, and so does a `widgets::table()`, which says how many there are and where in it each cell is.

`accessibility::reduced_motion` puts things where they go at once and stops what moves by itself. `accessibility::high_contrast` leaves only a few strong colors, nothing see-through and an outline around everything. Both follow what's set up in Windows, with its contrast theme's colors, or in the Linux desktop (its settings portal), until the app sets them to `on` or `off`. Shaders and drawing of your own can ask `accessibility::less_motion` and `more_contrast`.

## Using it in other software
Licenses of what gets compiled in:
* FreeType: the FreeType License, which asks for a credit in the documentation of software that ships it, e.g. "Portions of this software are copyright (c) 2026 The FreeType Project (https://freetype.org). All rights reserved."
* HarfBuzz (MIT style) and SheenBidi (Apache 2.0), only with `CELOSUI_SCRIPTS`: their license texts have to be shipped with the software
* The lists of Thai, Lao, Khmer and Burmese words, only with these in `CELOSUI_SCRIPTS`: the Unicode License and two more like BSD's, `assets/scripts/words-license.txt` has to be shipped with the software
* Poppins, JetBrains Mono and Noto (the fonts in `assets/`, and what `CELOSUI_CJK` downloads): SIL Open Font License 1.1, its text (`assets/OFL.txt`) has to be shipped with the software
* stb_image: public domain or MIT

On Windows, release builds don't load DLLs from next to the executable, so a DLL someone places there (e.g. in Downloads) can't run inside it. `ui::run()` and `celosui_app()` see to that, `OWN_DLLS` is for an app that comes with some. Software that uses neither should do the same:
* call `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)` first thing in `main`
* link the C runtime statically (`/MT`) and pass `/DEPENDENTLOADFLAG:0x800` to the linker, see `cUI.vcxproj`

Release builds also turn on Control Flow Guard (`/guard:cf`) and CET shadow stack support (`/CETCOMPAT`). On Linux the CMake build asks for the usual hardening (stack protector, fortify, full RELRO, non-executable stack, PIE) instead of relying on the compiler defaults.

## Known issues
* Rounding a window that uses the Windows blur gives weird looking edges, use the shader background for rounded windows (see Effects)
* On X11 without a compositor the window isn't see-through, the parts that should be (like rounded corners) are black

## TODO

To find todos in the code, search all files for "CTODO". This keeps them apart from the todos of the libraries it uses.
