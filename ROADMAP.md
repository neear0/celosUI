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

## Do first

Merope already had to work around each of these.

1. **Make it a library.** CelosUI's CMake only builds the demo program, so Merope lists CelosUI's source files itself (the demo's `main_window.cpp` and `sidebar.cpp` included) and copies its shader build step.
   - Add a `celosui` library target and move the demo into `examples/`.
   - Add a `celosui_add_shader()` CMake function, so apps can build their own shaders, like Merope's five backgrounds.
2. **A text box of its own.** CelosUI has no text input now that ImGui's core is gone. Merope's `input_text`, `input_area` and `text_layout`, with their tests, are a starting point. What they still lack:
   - typing Chinese, Japanese and Korean through the Windows input method
   - undo and redo
   - Ctrl+arrow word jumps and double-click to select a word
   - a password mode

   CelosUI should also handle typed characters itself, emoji included, so apps don't need a hook on its window like Merope's.
3. **Text that covers real text.**
   - CelosUI only includes the basic Latin-1 characters by default, so č, ž, ł, curly quotes, em dashes and "…" show as missing characters. Model replies in Merope are full of them. Merope adds the missing ranges by hand.
   - Merope's copy of `text.cpp` draws characters Poppins doesn't have (Greek, Cyrillic, Japanese, emoji, arrows) through DirectWrite, Windows' own text renderer. That belongs in CelosUI's `render::text`. It still keeps the rule that fonts only come from memory compiled into the binary. On Linux, embed a fallback font instead.
   - Embed a monospace font: an open-licensed one such as JetBrains Mono or IBM Plex Mono, taken from its own release. Also embed Poppins Italic. Poppins does come in italic, but CelosUI only embeds Regular and Bold. That ends the slanted fake italics and the code blocks that don't line up.
   - Consider moving to Dear ImGui 1.92's font system. It draws each character the first time it's needed, and one font works at any size, which also makes DPI changes cheap. It's real work, because CelosUI's copy of ImGui is heavily trimmed.
4. **A proper window.** Move Merope's window code into CelosUI's `platform::`:
   - resizable edges on the borderless window
   - maximize and full screen
   - pulling a maximized window down to restore it under the pointer
   - double-click on the title bar

   Also rescale when the window moves to a monitor with a different DPI (CelosUI only reads the DPI when it creates the window). Add an `on_message` callback for hotkeys, the tray and session changes.
5. **Idle should mean idle.** CelosUI draws a new frame at every screen refresh, forever. Merope only pauses while minimized or covered. Draw only when there's input or a running animation, so an app sitting in the tray uses almost no GPU.

## Then, polish

- **Theme tokens.** Widgets should read named roles instead of each having its own colours: background levels, text (normal, dimmed, disabled), thin borders, accent, and warning and error colours. Ship the graphite theme from Merope's Nocturne interface as a built-in preset. Make glow, glass, gradients and grain optional, so the default look is flat.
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

Start with the library target, because every file moved into CelosUI after that also has to be added to Merope's hand-written list until it exists.
