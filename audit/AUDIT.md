# CelosUI audit

State of `master` at `812283a`, 23 December 2026. The findings describe that state. What has been fixed since is listed here.

## Status

| Finding | State |
|---|---|
| A1 startup crash, A2 lost click, A3 scroll lag, A4 minimized CPU | Fixed |
| A5 repeated labels | Debug builds log them. Labels still have to differ. |
| A6 slider, A7 late fonts, A8 image limit | Fixed. A font can be added at any time. |
| A9 color picker keys | Fixed. Typing a hex value has to wait for the text box. |
| A15 debug logging | Fixed |
| A16 leftovers | The wrong file names in comments are fixed, the rest is open |
| W4 minimized on Windows | Changed like A4, not run yet |
| A10 text on a combo's picked row, A12 scale drift | Fixed |
| A11 demo in the library, always on top, A13 shader time | Fixed. The shared active tab and minimize and close are open |
| W2 dragging through another window | Changed, it goes by the window's own clicks now |
| A14, W1, W3, licensing | Open |

On Windows, the fixes to A2 and W4 have only been compile-checked.

## Summary

CelosUI is in good shape for its size: about 5,000 lines of its own code, shaders included, consistent, well commented, and clean under sanitizers, Vulkan validation and static analysis. The problems are in cases the demo never reaches, such as two buttons with the same label or a font added later. Those are the first things an app will hit once CelosUI is a library.

| | Count |
|---|---|
| Fix first | 4 |
| Fix before other apps build on it | 7 |
| Smaller | 5 |
| Windows, from reading only | 4 |

**The Windows version was not run.** Its code was read, and the platform and core files were compile-checked with MinGW, which found no errors. The Direct3D shaders were not compiled. Everything about Windows below needs checking on a Windows machine.

## Fix first

### A1. The Linux demo stops at startup
Reproduced. Built with the README's command or as Debug, it ends with `glfwGetMouseButton: Assertion 'window != NULL' failed`. `initialize::context()` watches the left mouse button (`ui/initialize.cpp:9`) before there is a window. A Release build hides it.

**Fix:** `platform::key_held()` returns false while there is no window. The README's command should also set `-DCMAKE_BUILD_TYPE=Release`.

### A2. The first click after switching back to the window is lost
Reproduced in the real window on Linux. After Alt+Tab away and back with the mouse left where it was, clicks do nothing until the mouse moves. Losing the focus sets the mouse position to "nowhere" (`ui/input.cpp:78`), and nothing asks for it again when the focus returns. Windows may hide this by sending a mouse move of its own.

**Fix:** send the current position when the window gets the focus. The same is worth doing with every button press.

### A3. Scrolling while moving the mouse falls behind
Reproduced with fed-in input. A mouse move and a wheel step never go into the same frame (`ui/input.cpp:46` and `:61`), so one pair takes two frames. When a mouse or touchpad sends one pair a frame for 5 seconds, the UI ends up 5 seconds behind, and clicks and keys wait in the same queue. How often this happens depends on the device. Free-spinning wheels and touchpads are the likely ones.

**Fix:** let moves and wheel steps share a frame, and only split them around button presses.

### A4. A minimized window uses half a CPU core on Linux
Measured at 54% of a core. Nothing waits for the display once drawing stops (`ui/glfw/platform_glfw.cpp:125`), so the loop runs as fast as it can.

**Fix:** wait for events while minimized.

## Fix before other apps build on it

### A5. Two items with the same label break each other, silently
Reproduced.
- Of two buttons called "Save" in one place, the second can't be clicked.
- Of two groupboxes with the same title on one tab, the second replaces the first one's content.

Ids come from labels, so some rule is needed. What's missing is any warning.

**Fix:** report a repeated id in Debug builds, on screen or in the console.

### A6. A slider changes a value nobody touched
Reproduced. A slider from 0 to 100 shown for a value of 150 sets it to 100 and reports a change (`ui/widgets/slider.cpp:35`). Opening a settings page could overwrite saved settings. A NaN value reports a change every frame.

**Fix:** only write the value when a key or the mouse moved it.

### A7. A font added after the first frame crashes the app
Reproduced: drawing with it reads through a null pointer. The font atlas is only built on the first frame, and nothing says so. `resources::fonts::add()` returns a font as if it had worked.

**Fix:** refuse with a message for now. The roadmap's glyph cache removes the limit.

### A8. Images on Linux run out at 62
From reading, confirmed in part. The Vulkan descriptor pool holds 64 textures (`ui/glfw/vulkan_create.cpp:135`), two of which are the font and the glass. Going past it broke Vulkan's rules under validation. The software driver used here allowed it. A driver that refuses ends the program, because any Vulkan error calls `abort()` (`:10`).

**Fix:** add another pool when one is full, and let `create_texture()` return null on failure.

### A9. The color picker can't be used with the keyboard
Reproduced. Enter opens it, but none of its three areas takes the focus (`ui/widgets/color_edit.cpp:26`). There is also no hex input, so a keyboard user can only pick a preset.

### A10. Text on a combo's picked row is hard to read in the dark theme
Computed, and visible in a screenshot. White text on the accent has a contrast of 1.8 to 3.2 with the preset accents. The usual minimum is 4.5. `themes::text_on()` already solves this for the segmented control and titles. This changes how one row looks, so it's a design decision.

### A11. The demo is wired into the library
- `ui::render()` calls the demo's `main_window()`.
- Groupboxes place themselves by the demo's sidebar and title bar.
- Tabs share one global: a second tab bar reports no active tab (reproduced).
- The window always stays on top of others, on both systems, and no setting turns that off.
- There is no minimize or close button, and no function to do either.

The roadmap's library step covers the first two. The others aren't on it.

## Smaller

- **A12. Sizes drift when the scale changes.** Going from 100% up to 175% and back leaves the popup margin at 1 instead of 3 and the title bar padding at 3 instead of 2. It doesn't show today because the scale is set once. Rescaling between monitors has to start from the original sizes each time.
- **A13. Animations get choppy in an app left open for days.** Shader time is a 32-bit float counted from startup. Its smallest step is 8 ms after a day, 16 ms after three and 63 ms after a week.
- **A14. Scroll areas and popups are never freed.** Each distinct one keeps about 1.3 KB until the app closes. This only matters for apps that make them from changing names.
- **A15. Debug logging never prints on Linux.** It checks `_DEBUG`, which only Visual Studio sets.
- **A16. Leftovers.** Comments point to `scroll_area.cpp` and `imgui/functions/`, which no longer exist. The README describes `CTODO` markers, and there are none. `Poppins-Light.ttf`, `variables::temporary` and `platform::screen_size()` are unused.

## Windows, from reading only

- **W1. The swap chain never follows the window's size**, and a lost graphics device goes unnoticed, because the results of `Present()` are ignored (`ui/win32/platform_win32.cpp:62`). Linux ends the program instead.
- **W2. Clicks meant for another window can drag this one.** Dragging checks the mouse button and pointer position system-wide (`ui/window_drag.cpp:17`), not whether the click landed on CelosUI. It can happen when another always-on-top window covers the title bar.
- **W3. Release builds open a console window** next to the app. Both build systems use the console subsystem.
- **W4. A minimized window may loop like on Linux.** `present()` has no check for it, and whether `Present()` waits then depends on Windows.

## Licensing and assets

- `LICENSE.txt` is Dear ImGui's only. CelosUI's own code has no license. The repository is a fork of `mistline/celosUI`, so whoever wrote the original has a say in it.
- The Poppins license text is missing, though the README says it has to ship. (Fixed: `assets/OFL.txt`.)
- `assets/images/test.png` looks like a frame from an anime. It's compiled into every build, and nothing says where it came from. Replace it with an image you own before anyone ships this.

## Security and dependencies

No reachable vulnerability was found. Fonts and images only come from the binary, downloads are checked against fixed hashes, and release builds have the usual hardening. No passwords or keys turned up in a search of the history.

| Dependency | Here | Newest | Notes |
|---|---|---|---|
| FreeType | 2.14.3 | 2.15.0 | 2.15.0 fixes [CVE-2026-50811](https://security-tracker.debian.org/tracker/CVE-2026-50811) and [CVE-2026-95512](https://security-tracker.debian.org/tracker/CVE-2026-95512). CelosUI doesn't call the first one's function or compile the second one's font loader. Update when convenient. |
| GLFW | 3.4 | 3.5.1 | CelosUI patches 3.4's source, so the patch has to be checked when updating. |
| stb_image | 2.30 | not checked | [CVE-2026-5186](https://security-tracker.debian.org/tracker/CVE-2026-5186) is in the GIF loader, which isn't compiled in. Two more reports, CVE-2026-5185 and CVE-2026-5313, couldn't be read, so check them before loading images from outside the app. |
| Dear ImGui | 1.90.1, trimmed | 1.93.1 | Too far changed to update. Fixes have to be carried over by hand. |

## Performance

From the core alone, without a window or GPU, on a 4-core cloud machine:

| Measured | Result |
|---|---|
| Building the Widgets tab | 0.02 ms a frame |
| Memory allocations by the UI, once settled | 0 |
| Draw commands, callbacks included | 68, for 19 effects |
| Executable, Release | 2.0 MB |

**This corrects the roadmap in pull request 1.** It says 45 allocations a frame. The UI itself makes none, so they come from the window system or the graphics driver. "Look values up by id instead of by `std::string`" therefore won't lower that number.

That pull request also has the measurements with a window: most CPU time goes to asking the X server for the window's position, and most drawing goes to the glass. Neither was measured again.

## How it was checked

- All of CelosUI's own code was read. Of Dear ImGui and stb, only what CelosUI calls.
- Release, Debug and default builds on Ubuntu 24.04 with GCC 13.
- The demo ran on a virtual display with a software Vulkan driver, switching tabs and themes under the address and undefined-behaviour sanitizers and Vulkan validation. There were no errors. 112 bytes leaked, none traced to CelosUI's code.
- clang-tidy and cppcheck found nothing worth fixing in CelosUI's code.
- `tests/checks.cpp` (then `audit/repro/`) is a program that checks A3, A5, A6, A7, A9, A10 and A12 without a window. Every line should turn to `ok` as they're fixed, and it can grow into the first test suite.

**Not checked:** anything running on Windows, a real GPU, KDE's blur, Wayland, several monitors, and Merope.

## Suggested order

1. **A1 to A4.** All small.
2. **CI** building Linux and Windows, with `tests/checks.cpp` as its first tests. It would have caught A1.
3. **A5 to A8**, before or along with the library step, because they affect every app.
4. **W1 to W4** on a Windows machine.
5. **Licensing**, before anyone else uses the code.
