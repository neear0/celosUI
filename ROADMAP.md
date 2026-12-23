# CelosUI roadmap

## The aim

Keep CelosUI's immediate-mode way of writing UI, and give it the polish of a finished app. Dear ImGui is built for developer tools. CelosUI's history already points at finished products: it has been replacing ImGui's parts with its own core, input, layout and widgets, one by one.

Merope, an app built on CelosUI, is a good test of that. It had to add a lot around CelosUI:

- its own 1,400-line widgets file
- a text layout engine and a Markdown view
- a modified copy of CelosUI's `render/text.cpp`
- a hook on CelosUI's window to receive the messages it ignores
- about 50 CelosUI paths listed by hand in its CMake file

The next app will need most of that too. The goal is that a polished desktop app needs nothing outside CelosUI.

## Direction

**Performance is what sets CelosUI apart.** It should look like a finished app and cost less to run than any other way of building one: almost nothing while idle, an instant response to input, and no slowdown with thousands of rows. It's C++ all the way down, with no browser, script engine or layout pass over a retained tree in the way, so what a frame costs is up to us.

**Next to it: shaders anyone can add, and a look that can be changed all the way down.** A new shader should be one file and one call, and an app should be able to make CelosUI look like its own without editing CelosUI. See Shaders and Customization.

The rules that follow from it:

- **The design stays as it is.** Performance work makes the same picture for less. Screenshots from before and after are compared, and a visible difference is a bug.
- **Measure first.** A performance change comes with its numbers from before and after, from the benchmark below.
- **Options cost nothing until they're used.** A shader or an override an app doesn't use adds no work to its frames.
- **Pay only for what's on screen.** Work follows what's visible and what changed, not how much the app holds.
- **Never wait on the system in a frame.** What the window can tell us through an event isn't asked for every frame.
- **Dear ImGui keeps shrinking.** What's left of it is the drawing layer: basic types, draw lists, fonts and the two renderers. Parts get replaced where that makes CelosUI faster or its API cleaner, not for its own sake. FreeType and stb stay.

## Done

- **CelosUI is a library** (`celosui::celosui`), the demo is in `examples/demo/`, and `celosui_add_shader()` compiles, embeds and registers a shader from one line of CMake. The renderers don't list effects by hand any more.
- **The benchmark**, off-screen drawing, tests and CI on Linux and Windows.
- **The window isn't asked for its size and position every frame.** Building a frame in a real window went from 1.3 to 0.07 ms, and from 40 memory allocations to none (Linux, virtual display).
- **Idle means idle.** A frame that would look the same isn't drawn, and the window waits for events once nothing moves. The animated background and sliding titles pause while the window isn't focused: the demo then takes about 0% of a core.
- **A shader is one function in one file**, with named parameters that become a C++ struct, on any widget, reloaded while a debug build runs. See Shaders.
- **Text boxes:** one line, many lines, passwords and numbers, with selection, undo, the clipboard and input methods.
- **The look can be changed all the way down:** in a theme, for a scope or for one widget, and an app can draw a widget itself. See Customization.
- **Glass only copies what it looks at**, and shares a copy where the picture stays exactly the same: 0.67 million pixels a frame instead of 2.88 million on the Widgets tab.

## Performance

### Where it stands

This is where it stood before the above.

Measured on 2026-12-23: the demo's Widgets tab at 800x600, a Release build on Linux, on a virtual display with a software Vulkan driver and a 2.1 GHz Xeon. Medians of 120 frames, without presenting. Good for finding what's slow, not for comparing with other frameworks: that needs a real GPU and display, and Windows hasn't been measured.

| What | Now |
|---|---|
| Building the whole UI (every widget, layout, draw lists) | 0.1 ms |
| Asking the X server for the window's size, position and the pointer | 1.7 to 2.4 ms, nearly all of it waiting |
| The same tab with 20,000 widgets in it, nearly all scrolled out of view | 5.5 ms to build |
| Memory allocations | none by the UI itself, about 45 a frame by the window system calls above |
| Draw calls | 30, plus 38 callbacks that switch shaders for 19 effects |
| Frosted glass | 6 blurs a frame, each copies the whole frame and reads 49 samples a pixel |
| Minimized | about 5,000 empty loops a second, over half a CPU core |
| Demo executable | 2.0 MB |

The widgets are already fast. The time goes to waiting on the window system, blurring the same glass again, and drawing frames nobody needs.

### Goals

Targets to aim for, to be adjusted once there are numbers from real hardware:

- **Idle:** no frames and close to 0% CPU and GPU when nothing moves, minimized or not.
- **CPU:** under 0.2 ms a frame for a normal window, everything but presenting included.
- **Big lists:** 100,000 rows cost the same as the 20 that show.
- **Allocations:** none in a frame once the UI has settled. The UI is there already, the window system calls are what's left.
- **Input:** a click or key shows in the next frame the display can show.
- **Startup:** the first frame within 100 ms of starting. Not measured yet.

### How to get there

In this order, the cheapest wins first:

1. **A benchmark.** *Done.* The demo with a fixed time step and scripted input, printing CPU and GPU time, draw calls, allocations and startup time. It shares the off-screen drawing with the tests (see Code work). CI fails when draw calls or allocations go up, since those don't depend on the machine.
2. **Stop asking the window system.** *Done.* Keep the window's size, position, minimized state and scale from its events. `window::drag()` only needs the pointer's screen position while dragging. That also takes away the frame's memory allocations. On Windows, don't call `SetWindowPos()` every frame to stay on top.
3. **Idle means idle.** *Done.* See Do first. While minimized, wait for events instead of looping.
4. **Cheaper glass.** *Copying only the part of the frame under the glass is done.* Copying once for all the panels on a tab would be possible, but changes the edges of panels closer together than the blur's radius by a few color steps, so it isn't done. What's left: blur at a lower resolution where it can't be told apart, and keep the result while nothing behind it changes.
5. **Skip what's out of view.** A list that only builds its visible rows (see Widgets), and measured text kept between frames.
6. **Cheaper lookups.** Look values up by id instead of by `std::string` (`variables::config`, the font and image maps). They don't allocate with the demo's short names, but hash the text every time, and longer names would allocate.
7. **Fewer draw calls.** One shader that draws rounded rectangles, borders, gradients and glows from data for each shape, so effects no longer break up the draw list.
8. **Lower latency.** The flip-model swap chain on Windows (see Code work), and reading input as late as possible before drawing.

## Shaders

*Done, apart from what's listed at the end.* A shader is written once in HLSL and compiled for both Direct3D 11 and Vulkan. It's one file and one call, the README has the guide:

```hlsl
// shaders/aurora.hlsl
#include "effect.hlsli"

parameter(color, color_a, accent)
parameter(color, color_b, background)
parameter(float, speed, 0.5)

float4 effect_main(float2 uv, float2 pixel) // uv: 0 to 1 across the shape
{
    float wave = sin(uv.x * 6.0 + time * speed);
    return lerp(color_a, color_b, uv.y + wave * 0.1);
}
```
```cpp
effects::draw(core::drawlist(), min, max, shaders::aurora{ .color_b = blue, .speed = 2.f });
```

What it took:

1. **Adding a shader is adding a file.** *Done.* `celosui_add_shader()` compiles it, embeds it and registers it by name. Nothing in CelosUI or its renderers lists effects by hand, and the built-in ones go through the same path.
2. **The boring parts are done for you:** *Done.* the entry point, rounded corners, antialiased edges, clipping and fading along with a tab. A shader only says what color a pixel is.
3. **Named parameters**, with one declaration for the shader and the C++ side so they can't drift apart. *Done.* On Vulkan the constants moved from push constants, which only had room for 112 bytes, to a buffer.
4. **Inputs to play with:** *Done.* time, the mouse, hovered and held amounts, the theme's colors, an image, and what's behind the shape.
5. **On any widget.** *Done.* A button, panel, title or the window's background takes a shader as its fill (`style::fills`), for the whole app or one scope.
6. **Reload while running, in development builds only.** *Done.* Save the file and the window shows it, and a mistake prints the compiler's message and keeps the last version that worked. Release builds still compile nothing at runtime.
7. **Costs in sight.** *Done.* `celosui_benchmark --shaders` shows GPU time for each shader. A shader that uses time counts as an animation, so the window knows when it can idle.
8. **Examples to start from:** *Done.* A gallery in `examples/shaders/` and a guide in the README.

What's left: shaders that reach past their shape like the glow does, a picture and what's behind it in the same shader, and `effect_main()` shaders in the Visual Studio project, which would need its build to run the script that reads the parameters.

## Customization

The default look stays as it is. What changes is how far an app can go from it:

1. **Tokens first.** *Done for colors, the sizes that belong to one widget and speeds (`style::t_look`).* Every color, size, rounding, spacing and duration a widget uses has a name in the theme. The spacing and rounding shared by all of them are still in `style::general` and `style::frame`.
2. **Change it at any level:** *`style::scoped` does this for every value in `style`.* the whole app, one part of the window, or one widget. Closest wins, and it goes back by itself at the end of the scope.
3. **Per state.** *Done.* Idle, hovered and held each have their own values, with the easing between them. Focus is the ring, disabled fades the widget.
4. **Swap the drawing, keep the behavior.** *Done for buttons, tabs, checkboxes, toggles, sliders and combos (`style::drawing`).* An app can draw its own button or slider while CelosUI still handles the mouse, the keyboard, layout and accessibility.
5. **Building blocks.** *`widgets::item()` and tones are there, a guide to writing a widget isn't.* What the built-in widgets are made of is public and documented, so an app's own widgets are first class.
6. **Themes as data.** *Done, apart from files.* A theme is one struct an app can copy, change and switch to at runtime with everything easing over. Loading one from a file can be added on top.
7. **Fonts, icons and layout sizes** (*open*) belong to the theme too, not only colors.

`style::limits` stays as the guard for what an app lets its *users* change. The app's developer can go past it.

Overrides are looked up by index in flat arrays, not by name in a map, so a customized widget costs the same as a plain one.

## Fix now

- **The Linux demo stops at startup** *(fixed)* when it's built the way the README says, or as Debug. `initialize::context()` watches the left mouse button before there's a window, and GLFW asserts. `key_held()` should say no until there is one, and the README's command should set `CMAKE_BUILD_TYPE=Release`.
- **A minimized window loops as fast as it can** *(fixed)* on Linux, see Performance.
- **Licenses.** `LICENSE.txt` is only Dear ImGui's. CelosUI's own code needs one, and Poppins needs its license text next to it.

## Do first

Merope already had to work around each of these.

1. **Make it a library.** *Done.* CelosUI's CMake only builds the demo program, so Merope lists CelosUI's source files itself (the demo's `main_window.cpp` and `sidebar.cpp` included) and copies its shader build step.
   - Add a `celosui` library target and move the demo into `examples/`.
   - Add a `celosui_add_shader()` CMake function, so apps can build their own shaders, like Merope's five backgrounds. It's the first step of Shaders.
2. **A text box of its own.** *Done:* `text_box()`, `text_area()` and `number()`, written new instead of taken from Merope. What's left:
   - characters the font doesn't have still show as missing, also while typing, that's the text work below
   - on Linux an input method shows what it's putting together in a window of its own, not where it's typed
   - typing in a megabyte of text lays out all of it again for each key (about 2.5 ms), only the paragraph that changed would do
   - text from right to left
3. **Text that covers real text.**
   - CelosUI only includes the basic Latin-1 characters by default, so č, ž, ł, curly quotes, em dashes and "…" show as missing characters. Model replies in Merope are full of them. Merope adds the missing ranges by hand.
   - Merope's copy of `text.cpp` draws characters Poppins doesn't have (Greek, Cyrillic, Japanese, emoji, arrows) through DirectWrite, Windows' own text renderer. That belongs in CelosUI's `render::text`. It still keeps the rule that fonts only come from memory compiled into the binary. On Linux, embed a fallback font instead.
   - Embed a monospace font: an open-licensed one such as JetBrains Mono or IBM Plex Mono, taken from its own release. Also embed Poppins Italic. Poppins does come in italic, but CelosUI only embeds Regular and Bold. That ends the slanted fake italics and the code blocks that don't line up.
   - Draw each character the first time it's needed instead of all of them at startup, with one font for any size. That also makes DPI changes cheap and startup faster. Dear ImGui 1.92's font system does this, but moving to it is real work, because CelosUI's copy of ImGui is heavily trimmed. A glyph cache of our own on FreeType fits the direction better. Decide before the rest of the text work.
4. **A proper window.** Move Merope's window code into CelosUI's `platform::`:
   - resizable edges on the borderless window
   - maximize and full screen
   - pulling a maximized window down to restore it under the pointer
   - double-click on the title bar

   On Windows the swap chain has to follow the window's size first, nothing calls `ResizeBuffers()` yet.

   Also rescale when the window moves to a monitor with a different DPI (CelosUI only reads the DPI when it creates the window). Add an `on_message` callback for hotkeys, the tray and session changes.
5. **Idle should mean idle.** *Done.* CelosUI draws a new frame at every screen refresh, forever. Merope only pauses while minimized or covered. Draw only when there's input or a running animation, so an app sitting in the tray uses almost no GPU.
   - The shader background and the sliding groupbox titles never stop moving, so a window with them is never idle. Without changing the design, they pause while the window is minimized, covered or not focused, and pick up where they stopped. In a focused window they keep moving.

## Then, polish

- **Theme tokens.** The first step of Customization. Widgets should read named roles instead of each having its own colours: background levels, text (normal, dimmed, disabled), thin borders, accent, and warning and error colours. Ship the graphite theme from Merope's Nocturne interface as a built-in preset. Make glow, glass, gradients and grain optional. The default look stays as it is for now, a flat one is a later decision.
- **Widgets Merope needed:**
  - tooltips, context menus, dialogs and toasts
  - a list you pick from with the keyboard, like the slash menu
  - a long list that only draws the rows on screen, like the chat transcript
  - a scroll view with a proper scrollbar thumb
  - progress bars and spinners
  - underline tabs and icon buttons
- **Layout helpers.** Rows and columns with fixed, stretching and minimum sizes. Also a way to measure something before drawing it: Merope has to compute the approval card's height in a separate function.
- **Accessibility.** Support Windows' accessibility interface (UI Automation), so screen readers such as Narrator and NVDA can read the UI. Make reduced motion and high contrast CelosUI settings, not something each app adds.

## Code work

What the codebase needs to grow in that direction:

- **CI** that builds Windows and Linux, Debug and Release. *Done.* There is none, and the startup crash above is what it would have caught.
- **A clear line between library and demo.** *Done.* `ui::render()` calls the demo's `main_window()` itself, and groupboxes place themselves by the demo's sidebar and title bar. The app should pass in its own window, and groupboxes should take the room they're given.
- **A public API without ImGui's names.** `ImVec2`, `ImColor`, `ImRect` and `ImGuiID` are all over it. Types of our own, with aliases for a while so Merope keeps building, are easiest before more is built on top.
- **Errors that can be recovered from.** A lost graphics device ends the program on Linux and goes unnoticed on Windows. Both should create it again.
- **Testing built in:**
  - drawing off-screen, so tests never open a window
  - a fixed time step per frame
  - a way to feed in input directly, instead of sending messages to a real window
  - saving a frame as a PNG (Merope's capture code)
  - CelosUI's own tests for layout, keyboard navigation and text (it has none yet)
- **Swap chain.** CelosUI uses Direct3D's older presentation mode, which the debug layer warns about. The newer flip mode has lower lag and resizes more cleanly. Keeping the see-through window with it means going through DirectComposition.
- **State in one object instead of globals** (`style::scale`, `ui::time`, `variables::config`). That's the step towards several windows and tests that don't affect each other.
- **Embedded data.** `font_data.cpp` is 19,500 lines of byte arrays. A Windows resource file or `#embed` would build faster, and apps could choose which fonts they ship.

## Keep as it is

Its own core and keyboard navigation, fonts only from memory compiled into the binary, shaders compiled at build time, and its small size. Those are what set it apart.

## One idea beyond that

Once the text box and text work are in, Merope's chat pieces could become an optional CelosUI chat kit. That's the Markdown view, the message box, the approval card with its diff, the tool rows and the slash menu. A lot of apps now include an assistant.

## Where to start

Next is the text work: every character, the first time it's needed. Then a proper window.
