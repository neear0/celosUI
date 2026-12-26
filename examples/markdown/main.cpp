#include <ui/ui.h>
#include <ui/markdown/markdown.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#ifdef _WIN32
#include <Windows.h>
#endif

// shows a markdown file, and what's new in it each time it's saved:
//
//   celos_markdown README.md
//
// without a file it's an answer that comes in bit by bit, like one over the network

using namespace celosia;

static const std::string answer = R"(# How to show an answer

One call shows all of it, and it can be **called with more** in every frame. Only what's *new* is read, so it costs the same however long the answer gets.

```cpp
widgets::markdown("Answer", answer, { .growing = !done });
```

1. What isn't finished yet looks as if it was: a word is bold from its first letter on.
2. Everything can be selected and copied:
   - with the mouse, or `Ctrl+A` for all of it
   - with its bullets and numbers
3. Links open in the browser, like [the rules it goes by](https://spec.commonmark.org).

> Tables, tasks and ~~crossed out~~ words work the way they do on GitHub.

| What | How often | How long |
|:-----|:---------:|---------:|
| Reading what's new | when it's there | 2 µs |
| Drawing a page | every frame | 13 µs |

- [x] Show an answer
- [ ] Wait for the next one
)";

static std::filesystem::path file;
static std::filesystem::file_time_type saved;
static std::string text;

static void read() {
	std::ifstream in(file, std::ios::binary);
	text.assign(std::istreambuf_iterator<char>(in), {});

	// a picture is the image by the name that's in the text. where it comes from is up to the app, here it's a file
	markdown::t_document document;
	document.read(text);
	for (const markdown::t_run& run : document.runs)
		if (run.picture >= 0) {
			const std::string name(document.address(run.picture));
			std::ifstream picture(file.parent_path() / name, std::ios::binary);
			const std::string png(std::istreambuf_iterator<char>(picture), {});
			resources::images::add(name, (const unsigned char*)png.data(), (int)png.size());
		}
}

static void read_again() { // looks twice a second if it was saved
	static double looked = -1.0;
	ui::animate_in(0.5f);
	if (ui::time - looked < 0.4)
		return;
	looked = ui::time;
	std::error_code missing; // an editor may be replacing it right now
	if (const auto now = std::filesystem::last_write_time(file, missing); !missing && now != saved) {
		saved = now;
		read();
	}
}

static void draw_window() {
	static double started = ui::time;
	bool growing = false;
	if (!file.empty())
		read_again();
	else { // 300 letters a second
		text = answer.substr(0, (size_t)((ui::time - started) * 300.0));
		if (growing = text.size() < answer.size(); growing)
			ui::animate();
	}

	window::begin("markdown", t_vec2(0.f, 0.f), ui::size);
	render::background();
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	render::groupbox::begin(("Markdown##" + file.string()).c_str(), file.empty() ? "Right-click for more" : "", render::groupbox::fullscreen); // each file is scrolled by itself
	const std::string_view link = widgets::markdown("##text", text, { .growing = growing });
	if (menu::context("text")) {
		const std::string selected = widgets::selected_text();
		if (menu::item("Copy", "Ctrl+C", false, !selected.empty()))
			platform::set_clipboard(selected);
		if (file.empty() && menu::item("Write it again"))
			started = ui::time;
		menu::end();
	}
	if (!file.empty() && link.ends_with(".md") && link.find("://") == link.npos) { // another file. links into the web open by themselves
		file = file.parent_path() / link;
		saved = {};
	}
	render::groupbox::end();
	window::end();
}

int main(int argc, char** argv) {
#ifdef _WIN32
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32); // see examples/demo/main.cpp
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
	if (argc > 1)
		file = argv[1];
	initialize::context();
	variables::title = { "celos", "Markdown" };
	platform::resizable = true;
	platform::topmost = false;
	style::titlebar::buttons = true;
	if (!platform::create("CelosUI Markdown", t_vec2(0.f, 0.f), ui::size))
		return 1;
	initialize::fonts();

	while (platform::poll())
		ui::render(draw_window);

	platform::destroy();
	initialize::destroy();
	return 0;
}
