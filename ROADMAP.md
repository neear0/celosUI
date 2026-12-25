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
- **Everything on screen is drawn by CelosUI's own code.** Dear ImGui is gone, its names still work for apps that use them. FreeType and stb stay.

## Done

- **CelosUI is a library** (`celosui::celosui`), the demo is in `examples/demo/`, and `celosui_add_shader()` compiles, embeds and registers a shader from one line of CMake. The renderers don't list effects by hand any more.
- **The benchmark**, off-screen drawing, tests and CI on Linux and Windows.
- **The window isn't asked for its size and position every frame.** Building a frame in a real window went from 1.3 to 0.07 ms, and from 40 memory allocations to none (Linux, virtual display).
- **Only what changed is drawn.** Every frame is compared with the last one, and what's the same stays on the screen as it is. With the software driver a hovered button or a typed letter takes a seventh of the time in the flat theme. The look Windows and KDE get, panels over a blurred desktop, takes 9% of a core while it's in front. It used to take two.
- **Idle means idle.** A frame that would look the same isn't drawn, and the window waits for events once nothing moves. The animated background and sliding titles pause while the window isn't focused: the demo then takes about 0% of a core. While it is they move 15 times a second, more can't be seen, and the window rests in between.
- **A shader is one function in one file**, with named parameters that become a C++ struct, on any widget, text or shape of your own, reloaded while a debug build runs. See Shaders.
- **Text boxes:** one line, many lines, passwords and numbers, with selection, undo, the clipboard and input methods.
- **The look can be changed all the way down:** in a theme, for a scope or for one widget, and an app can draw a widget itself. See Customization.
- **Glass only copies what it looks at**, and shares a copy where the picture stays exactly the same: 0.72 million pixels a frame instead of 2.88 million on the Widgets tab.
- **Glass is blurred at a lower resolution**, a quarter of the time for the same picture. With the software driver a frame of the Widgets tab went from about 48 to 30 ms.
- **Long lists only build the rows that show** with `widgets::list()`, and a text area only works out the lines around what changed.
- **Text and images never make a frame wait** for the graphics card on Linux, and only what's new of the text is sent. A frame with new characters takes 0.25 ms instead of 0.55 with the software driver, and doesn't get slower when the card is behind.
- **Gradients, glows and film grain don't switch shaders**, a frame of the Widgets tab has 35 draws and switches instead of 68.
- **An app opens right away, however much it has.** Shaders and images are made on other threads while it starts, and a frame only waits for the ones it shows: with twenty 1920x1080 images the first one takes 0.2 s instead of 1.2. The window opens with its first frame in it instead of being empty for 65 ms.
- **A look without the effects costs a quarter.** The graphite theme is flat: 6 draws a frame instead of 35 draws and shader switches, nothing is copied, and with the software driver it takes 5.5 ms instead of 24. Nothing in it moves by itself, so its window rests while it's in front too.
- **Markdown that costs the same however long it gets.** A page of it takes 13 microseconds of a frame, also when six letters of a 150 KB answer come in with each one. Showing those 150 KB for the first time takes 1.3 ms.
- **It only keeps what it uses.** The texture for text has one byte a pixel until an emoji shows, 0.5 MB instead of 2 and 16 instead of 64 when it's full of Chinese, and as much less again in the app's own memory. A window without glass has no copy of itself for it, 44 MB at 3840x2160. Plain shapes and the inside of rounded ones don't read a texture: with the software driver a frame of the flat theme is drawn in 2.8 ms instead of 4.3.
- **As many windows as an app needs**, with `windows::open()`. One that rests costs nothing while another moves, six of them at rest take 0.3% of a core.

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
- **Startup:** the first frame within 100 ms of starting. With drivers that draw in software the demo takes 74 on GitHub's Windows machines, 96 on its Linux ones and 135 on the one this was written on.

### How to get there

In this order, the cheapest wins first:

1. **A benchmark.** *Done.* The demo with a fixed time step and scripted input, printing CPU and GPU time, draw calls, allocations and startup time. It shares the off-screen drawing with the tests (see Code work). CI fails when draw calls or allocations go up, since those don't depend on the machine.
2. **Stop asking the window system.** *Done.* Keep the window's size, position, minimized state and scale from its events. `window::drag()` only needs the pointer's screen position while dragging. That also takes away the frame's memory allocations. On Windows, don't call `SetWindowPos()` every frame to stay on top.
3. **Idle means idle.** *Done.* See Do first. While minimized, wait for events instead of looping.
4. **Cheaper glass.** *Done.* Only the part of the frame under the glass is copied, and it's blurred at a half to a sixteenth of the size, depending on the radius. That takes a quarter of the time for the same picture, or a cleaner one: a big radius had speckles. Copying once for all the panels on a tab would be possible, but changes the edges of panels closer together than the blur's radius by a few color steps, so it isn't done. Where nothing changed behind it the blur is kept from the frame before (see 12).
5. **Skip what's out of view.** *Done.* `widgets::list()` only builds its visible rows, of any height: scrolling through 100,000 of them takes about 0.04 ms a frame to build, 20,000 without it take 1.5. A `text_area()` only works out the lines around what changed, and only looks through a piece of a long text in each frame for what the app did to it: with a megabyte in it a key takes 0.02 to 0.1 ms instead of 4.9, a frame without one 0.02 instead of 0.16. Keeping measured text between frames was measured and isn't worth it: measuring a label takes 20 to 160 ns, and looking it up by its text would take about as long.
6. **Cheaper lookups.** *Done.* `variables::config`, the fonts and the images are found by any text without making a `std::string` of it: 13 to 16 ns instead of 32 to 57, and long names don't allocate. They're still found by name, an id would have to be made from the name first, which costs the same.
7. **Fewer draw calls.** *Done for gradients, glows and film grain.* The shader that draws text and shapes draws them too (`ui/shaders/drawing.hlsl`), from data for each, so they don't break up the draw list: 21 draws and 14 shader switches on the Widgets tab instead of 30 and 38. With the software driver a frame takes as long as before, a real graphics card is still to be measured. What's left are the glass, the background and an app's own shaders. Rounded rectangles and borders could go the same way and need fewer vertices, but their edges would look slightly different.
8. **Lower latency.** *Done.* Input is read once the last frame is out of the way instead of before waiting for it, and frames no longer queue up. While something moves, input took 49 ms from being read to the screen on a simulated 60 Hz display. Now it's 17 with a Vulkan driver that can wait for a frame to show (`VK_KHR_present_wait`), and 33 with one that can't. On Windows at most one frame waits, with the flip-model swap chain (see Code work). That's still to be measured on a real display. `platform::low_latency` turns it off.
9. **Never wait for the graphics card.** *Done.* On Linux every new character, image and freed texture used to stop until the card had finished everything it was given, up to 20 ms when it was behind. What a frame needs is now sent along with it, and what it used is freed once it's done. Only the new part of the texture for text is sent, on Windows too: 2 KB for six new characters instead of 68. Changing a 1920x1080 image, for a video, takes 1.5 ms of a frame instead of 20. The buffers for the draw lists stay mapped, and a frame is handed to the screen once instead of once for every glass panel, which some cards do real work for. With two graphics cards it uses the one the system puts first, which in a laptop is the one the screen is connected to. Resizing a window still waits, but only 0.1 of the 0.6 ms it takes.
10. **Faster to start.** *Done.* `celosui_benchmark --start` measures it: of the demo's 135 ms on Linux, 55 go to the window and loading the graphics driver, 75 to the software driver drawing the first frame, and 3 to building it. What an app adds to that are its shaders and images, so those are made on other threads now, on both systems, and a frame only waits for the ones it shows. An image can be added before there's a window and is decoded while that is made. The demo has too little of both to gain from it. X11's list of accents is only read after the first frame, that saves another 20 ms on Linux. On Windows it takes 74 ms with a driver that draws in software, 34 of them for drawing the frame and 14 until the window is open, which it only is once the frame is done.
11. **Only the frames that can be seen.** *Done.* The background and the sliding titles move so slowly that at 15 frames a second a fifth of the pixels change from one to the next, by one step of their 8 bits. More often looks the same, so they move 15 times a second, whatever the display does, and the window rests in between. A 144 Hz display used to get 144 frames a second of them. With the software driver the demo in front takes 1.2 cores. It used to take 2.9, and those only managed 40 frames a second. A shader of an app's own says how often it moves with `fps`.
12. **Only the pixels that changed.** *Done.* The shapes of each frame are put next to the last one's, which takes 10 to 25 microseconds, and only the parts of the window where they're different are drawn, copied and blurred for glass, and handed to the screen. Glass changes along with what's behind it. So an app doesn't have to say what's new, and what's drawn is the same as drawn as a whole, pixel for pixel: the tests compare random shapes, glass and a used window both ways. With the software driver, in the flat theme, a frame for the mouse over a button went from 4.9 to 0.7 ms and one for a typed letter from 4.4 to 0.6. With panels over a blurred desktop the demo in front takes 9% of a core instead of two, and 31% while the mouse moves over it. The moving background of the glass look covers the window, so 15 frames a second are still drawn as a whole. The ones in between aren't: a frame is drawn into an image that always has the last one, and the window's own images, which take turns, get what they missed copied from it. With the mouse moving over the demo's buttons that's 60 frames a second for 1.3 cores, it used to be 43 for 2.9.
13. **A frame that fits, also while an edge is pulled.** *Done on Linux.* About half of the time the screen showed the window with a frame of the size it had before, and pulling the left edge shook the right one by up to 103 pixels. On Linux the window manager now waits for a frame of the new size and hears when it's there (`_NET_WM_SYNC_REQUEST`): GNOME and KDE don't show a wrong one anymore, and the other edges stay where they are. A new size is also drawn at once instead of with the next turn, so where nothing waits, in Openbox for example, 13 to 25% are left of the 50, with twice as many sizes a second. On Windows CelosUI pulls the edges itself. There the frame is drawn first, and the window changes right before it shows. On GitHub's machine, which draws without a graphics card, the frame is still late most of the time: the edge that should stay jumps by up to 37 pixels instead of 52. How that looks with a real one is still to be seen. The window's test looks at the screen while it pulls.

## Shaders

*Done.* A shader is written once in HLSL and compiled for both Direct3D 11 and Vulkan. It's one file and one call, the README has the guide:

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

1. **Adding a shader is adding a file.** *Done.* `celosui_add_shader()` compiles it, embeds it and registers it by name, and what it includes is found by itself. In Visual Studio the file only has to be in the project. Nothing in CelosUI or its renderers lists effects by hand, and the built-in ones go through the same path.
2. **The boring parts are done for you:** *Done.* the entry point, rounded corners, antialiased edges, clipping and fading along with a tab. A shader only says what color a pixel is.
3. **Named parameters**, with one declaration for the shader and the C++ side so they can't drift apart. *Done.* On Vulkan the constants moved from push constants, which only had room for 112 bytes, to a buffer.
4. **Inputs to play with:** *Done.* time, the mouse, hovered and held amounts, the theme's colors, two images or one and what's behind the shape, and how far the shape's edge is.
5. **On any widget, and on text.** *Done.* A button, panel, title or the window's background takes a shader as its fill (`style::fills`), for the whole app or one scope. It can go on around the widget, for a glow or a shadow, and text, icons and any other shape take one in place of a color.
6. **Reload while running, in development builds only.** *Done.* Save the file and the window shows it, and a mistake prints the compiler's message and keeps the last version that worked. Release builds still compile nothing at runtime.
7. **Costs in sight.** *Done.* `celosui_benchmark --shaders` shows GPU time for each shader. A shader that uses time counts as an animation, so the window knows when it can idle.
8. **Examples to start from:** *Done.* A gallery in `examples/shaders/` and a guide in the README.

## Customization

The default look stays as it is. What changes is how far an app can go from it:

1. **Tokens first.** *Done (`style::t_look`, and `t_sizes` for what all widgets share).* Every color, size, rounding, spacing and duration a widget uses has a name in the theme.
2. **Change it at any level:** *`style::scoped` does this for every value in `style`.* the whole app, one part of the window, or one widget. Closest wins, and it goes back by itself at the end of the scope.
3. **Per state.** *Done.* Idle, hovered and held each have their own values, with the easing between them. Focus is the ring, disabled fades the widget.
4. **Swap the drawing, keep the behavior.** *Done for buttons, tabs, checkboxes, toggles, sliders and combos (`style::drawing`).* An app can draw its own button or slider while CelosUI still handles the mouse, the keyboard, layout and accessibility.
5. **Building blocks.** *Done.* What the built-in widgets are made of is public and documented, so an app's own widgets are first class. `widgets::custom()` has what they all share, the README has a guide and `examples/own_widgets/` a few of them.
6. **Themes as data.** *Done.* A theme is one struct an app can copy, change and switch to at runtime with everything easing over. It can also be a text file, which is set again when it's saved while the app runs.
7. **Fonts, icons and layout sizes** belong to the theme too, not only colors. *Done.*

`style::limits` stays as the guard for what an app lets its *users* change. The app's developer can go past it.

Overrides are looked up by index in flat arrays, not by name in a map, so a customized widget costs the same as a plain one.

## Fix now

- **The Linux demo stops at startup** *(fixed)* when it's built the way the README says, or as Debug. `initialize::context()` watches the left mouse button before there's a window, and GLFW asserts. `key_held()` should say no until there is one, and the README's command should set `CMAKE_BUILD_TYPE=Release`.
- **A minimized window loops as fast as it can** *(fixed)* on Linux, see Performance.
- **Licenses.** `LICENSE.txt` is only Dear ImGui's. CelosUI's own code needs one, and the fonts' license text is in `assets/OFL.txt`.

## Do first

Merope already had to work around each of these.

1. **Make it a library.** *Done.* CelosUI's CMake only builds the demo program, so Merope lists CelosUI's source files itself (the demo's `main_window.cpp` and `sidebar.cpp` included) and copies its shader build step.
   - Add a `celosui` library target and move the demo into `examples/`.
   - Add a `celosui_add_shader()` CMake function, so apps can build their own shaders, like Merope's five backgrounds. It's the first step of Shaders.
2. **A text box of its own.** *Done.* `text_box()`, `text_area()` and `number()`, written new instead of taken from Merope. What an input method for Chinese, Japanese or Korean puts together shows where it's typed. On Linux CelosUI talks to IBus and Fcitx itself, over D-Bus, and falls back to X11's older way where it can't. When one crashes or hangs, what was put together stays and the keys arrive as plain letters. They don't see passwords. What's typed after tab, enter or a click waits until it's clear where that led, so a password manager that types a name, tab and a password at once doesn't leave the password in the first box.
3. **Text that covers real text.** *Done.* Each character is drawn the first time it shows, in any size, by a glyph cache of our own on FreeType, so ImGui's font code is gone. Characters Poppins doesn't have come from embedded fallback fonts (Greek, Cyrillic, arrows, math, symbols, emoji), Chinese, Japanese and Korean with `CELOSUI_CJK`. Poppins Italic and JetBrains Mono are embedded, and `celosui_embed_font()` adds an app's own. On Windows DirectWrite draws what no embedded font has, Windows reads its own fonts for that. Emoji can be in color, from Windows or an embedded font, with families, flags and skin tones put together. Text from right to left and scripts whose letters join (Arabic, Hebrew, Hindi and twelve more) come with `CELOSUI_SCRIPTS`, shaped by HarfBuzz once and kept while they show. `ui::right_to_left` lays out a whole UI from the right, an app's own widgets included. Lines break where Unicode says, for all text that wraps. Thai, Lao, Khmer and Burmese ones break between words, which they have no spaces for: a list of the words is compiled in with their fonts, half as big as ICU's and right more often. What's left:
   - Merope's own copy of the missing ranges and its `text.cpp` can go

4. **A proper window.** *Done.* `platform::resizable` lets the user pull its edges, double-click the titlebar to maximize it, and pull it back down from there. There's `maximize()`, `fullscreen()`, `minimize()`, `restore()` and `close()`, the UI rescales when it moves to a monitor with another DPI, and `on_message` sees every Windows message. GitHub tests it with a real window and mouse on both systems (`tests/window.cpp`). A window dropped at the edge of the screen snaps to it, on Linux too, with a preview of where it goes before it's let go, and Win+arrow works on Windows. `style::titlebar::buttons` puts minimize, maximize and close in the titlebar, on Windows 11 with the system's layouts over the maximize button. On Linux the window manager moves the window and pulls its edges where it can (`_NET_WM_MOVERESIZE`): on GNOME, KDE and Xfce it goes past the edge of the screen and snaps like any other there. Where it can't, or doesn't do what it says, CelosUI does it.

5. **Idle should mean idle.** *Done.* CelosUI draws a new frame at every screen refresh, forever. Merope only pauses while minimized or covered. Draw only when there's input or a running animation, so an app sitting in the tray uses almost no GPU.
   - The shader background and the sliding groupbox titles never stop moving, so a window with them is never idle. Without changing the design, they pause while the window is minimized, covered or not focused, and pick up where they stopped. In a focused window they keep moving.

## Then, polish

- **Theme tokens.** *Done.* The first step of Customization. Widgets read named roles instead of each having its own colours: background levels, text (normal, dimmed, disabled), thin borders, accent, and warning and error colours. Glow, glass, gradients, grain and the moving background each have a strength in the theme, at 0 they're not drawn. `themes::graphite` has none of them. It's meant after Merope's Nocturne interface, its greys can still be made the same. The default look stays as it is, a flat one in its place is a later decision.
- **Widgets Merope needed.** *Done:*
  - tooltips, context menus, dialogs and toasts
  - a list you pick from with the keyboard, like the slash menu: `widgets::suggestions()`
  - a long list that only draws the rows on screen, like the chat transcript: `widgets::list()`, with `follow` to stay at the end
  - a scroll view with a proper scrollbar thumb
  - progress bars and spinners
  - underline tabs and icon buttons
- **Layout helpers.** *Done.* `layout::row()`, `column()` and `grid()` with fixed, stretching, fitting and minimum sizes. `layout::measure()` says how big something is going to be before it's drawn: Merope had to compute the approval card's height in a separate function.
- **Accessibility.** *Done, apart from a try with Narrator and NVDA.* Windows' accessibility interface (UI Automation) and Linux' (AT-SPI, over D-Bus like the input methods), so screen readers can read the UI and use it. On Linux it was tried with Orca, the one of Ubuntu 24.04 and the newest. A reader never makes the UI wait. Reduced motion and high contrast are CelosUI settings (`accessibility::reduced_motion` and `high_contrast`) that follow the system's, on Linux through the desktop's settings portal.

## Code work

What the codebase needs to grow in that direction:

- **CI** that builds Windows and Linux, Debug and Release. *Done.* There is none, and the startup crash above is what it would have caught.
- **A clear line between library and demo.** *Done.* `ui::render()` calls the demo's `main_window()` itself, and groupboxes place themselves by the demo's sidebar and title bar. The app should pass in its own window, and groupboxes should take the room they're given.
- **A public API without ImGui's names.** *Done for the types and everything an app needs to start.* `ui/types.h` has `t_vec2`, `t_color`, `t_rect`, `t_id` and the like, their members are named like everything else (`rect.min`, `rect.width()`). A draw list is `t_drawlist` (`ui/render/draw_list.h`) with functions of its own (`fill_rect()`). ImGui's names still work for all of them, so Merope keeps building.
- **Errors that can be recovered from.** *Done.* A lost graphics device is made again in the next frame, with the fonts, images, shaders and textures that were on it. The app doesn't notice.
- **Testing built in.** *Done.* An app's test clicks, types and presses keys by what's written on things, off-screen and with a fixed time step, and compares pictures (`ui/testing/testing.h`, `examples/testing/`). CelosUI's own tests are in `tests/`.
- **Swap chain.** *Done.* CelosUI uses Direct3D's newer presentation mode (flip) through DirectComposition, which keeps the window see-through. Where there's no DirectComposition, like in Wine, it uses the older one.
- **State in one object instead of globals.** *Done.* A `ui::t_state` holds everything a UI remembers: its scale, sizes and theme, input, surfaces, what the widgets keep and `variables::config`. `ui::within in(state)` works on that one until the scope ends. The globals stay the way to use it, they're the UI being worked with, so a frame costs what it did. An app's other windows are one each (`ui/windows.cpp`), with a window, a swap chain and input of their own and the app's look and values.
- **Embedded data.** *Done.* The fonts are eight bytes to a number instead of one, which takes less than half the text and compiles faster, and an app only links the ones it uses.

## Keep as it is

Its own core and keyboard navigation, fonts only from memory compiled into the binary, shaders compiled at build time, and its small size. Those are what set it apart.

## One idea beyond that

A lot of apps now include an assistant, so what Merope has around its chat becomes a part of CelosUI, a piece at a time. They're widgets like the others, and an app that doesn't use them doesn't have them in its executable.

- **The Markdown view.** *Done (`widgets::markdown()`).* Written new, without a library. All but 42 of the 652 examples in CommonMark's specification come out the same, and those are HTML, which is shown as text, and bare links, which are links like on GitHub. All of a text can be selected and copied, Arabic and Hebrew go from right to left in it, and screen readers know what's a heading, a link or a table.
- **Code in colors.** *Done.* 69 languages, for code in Markdown and on its own (`widgets::code()`). On 1,300 files from real projects it was compared with Pygments: in most languages fewer than 20 of 10,000 letters have another color, at 170 to 280 MB a second.
- **The message box**, which grows with its text, and the slash menu over it. *Done.* It's a `text_area()` with `max_lines`, which has its new size in the same frame a line comes in. `widgets::suggestions()` takes the word at the cursor, for "/command" as well as "@name" in the middle of a text, says more about each of them, and only builds the rows that show. What's picked is put in with `widgets::complete()`, undo takes it back. `widgets::type()` does the same for an emoji or a quote.
- **What changed.** *Done (`widgets::diff()`, `widgets::patch()`).* Two texts are compared line by line, and in lines that only changed a little the words are marked. On 1,000 changes from this repository it finds slightly smaller ones than git does. The second text can still be coming in, and what `git diff` prints is shown the same way.
- **The approval card** with its diff. *Done (`widgets::ask()`).* It can't be answered in its first half second, a click that was meant for something else would allow it otherwise.
- **The tool rows**, which open and close. *Done (`widgets::fold()`).* With a spinner, a check mark or a cross for how far it is, and without them for everything else that isn't needed all the time.
- **All of it together** is in `examples/chat/`, with an assistant that's made up. A chat with 10,000 messages costs a frame as much as one with 4. *Left:* Merope using them, and what that shows is missing.

## Where to start

The numbered items above are done but for what they list as left. All of it still has to be tried on real hardware, above all on Windows.
