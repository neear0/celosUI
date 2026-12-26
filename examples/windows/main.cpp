#include <ui/ui.h>

#ifdef _WIN32
#include <windows.h>
#endif

// an app with more than one window: notes that open in a window each, and the settings for all of them. closing the first window only hides it,
// its icon next to the clock is still there then, and a new note can be started while another program is in front. starting it again shows the
// window of the one that runs. what's set and where the windows are is there again the next time, the notes aren't: they'd be files of their own

using namespace celosia;

struct t_note {
	int number; // its window goes by this, the title can change
	std::string title, text;
	bool is_new = true;
};
static std::vector<std::shared_ptr<t_note>> notes; // a note's window has it as well, so it's there for as long as that needs it
static bool light = false;
static std::string new_note_keys = "Ctrl+Alt+N"; // from anywhere
static bool keys_work = true;

static std::string window_of(const t_note& note) { return "Note##" + std::to_string(note.number); } // what's after the ## doesn't show

static void begin_window(const char* title, const char* subtitle) {
	window::begin(title, t_vec2(0.f, 0.f), ui::size);
	render::background();
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	render::groupbox::begin(title, subtitle, render::groupbox::fullscreen);
}

static void end_window() {
	render::groupbox::end();
	window::end();
}

static void draw_note(t_note& note) {
	variables::title.name = note.title.empty() ? "No title" : note.title; // in the titlebar and the taskbar
	begin_window("Note", "Saved nowhere, this is only an example");
	if (input::shortcut("Ctrl+W"))
		platform::close(); // this one, not the app
	if (std::exchange(note.is_new, false))
		core::edit(core::id("##text")); // it can be typed right away
	widgets::text_box("Title", &note.title);
	widgets::text_area("##text", &note.text, 0, { .hint = "Write something", .width = core::room().x }); // as many lines as there's room for
	end_window();
}

static void open_note(const std::shared_ptr<t_note>& note) {
	windows::open(window_of(*note), t_vec2(420.f, 340.f), [note] { draw_note(*note); }, { .resizable = true, .apart = true });
}

static void new_note() {
	static int number = 0;
	number++;
	notes.push_back(std::make_shared<t_note>(t_note{ number, "Note " + std::to_string(number) }));
	open_note(notes.back());
}

static void draw_settings() {
	begin_window("Settings", "For all of the windows");
	if (widgets::toggle("Light theme", &light))
		style::themes::set(light ? style::themes::light : style::themes::dark);
	widgets::color_edit("Accent", &style::general::main_color.value.x);
	widgets::shortcut("New note, from anywhere", &new_note_keys); // a click, then the keys
	if (!keys_work)
		widgets::paragraph("Another program has these keys, or the desktop doesn't give any away.");
	if (widgets::button("Close"))
		platform::close();
	end_window();
}

static void next_to_the_clock() {
	const platform::t_hotkey keys = platform::hotkey(new_note_keys, "New note");
	keys_work = keys.works;
	if (keys)
		new_note();
	if (platform::tray({ .tip = "Notes", .keeps_running = true }, [] {
		if (menu::item("New note", new_note_keys.c_str())) new_note();
		if (menu::item("Show all")) platform::show();
		menu::separator();
		if (menu::item("Quit")) platform::close();
	}))
		platform::show();
}

static void draw_notes() {
	next_to_the_clock();
	begin_window("Notes", "Each opens in a window of its own");
	if (widgets::button("New note") || input::shortcut("Ctrl+N"))
		new_note();
	core::same_line(8.f * style::scale);
	if (widgets::button("Settings"))
		windows::open("Settings", t_vec2(380.f, 360.f), draw_settings);

	std::shared_ptr<t_note> gone;
	for (const auto& note : notes) {
		core::push_id(note->number);
		layout::row({ layout::grow(), layout::fit(), layout::fit() },
			[&] { widgets::text(note->title.empty() ? "No title" : note->title.c_str()); },
			[&] { if (widgets::button("Open")) open_note(note); }, // one that's open comes to the front
			[&] { if (widgets::button("Delete")) gone = note; });
		core::pop_id();
	}
	if (gone) {
		windows::close(window_of(*gone));
		std::erase(notes, gone);
	}
	end_window();
}

int main() {
#ifdef _WIN32
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32); // see examples/demo/main.cpp
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
	platform::app_name = "Notes";
	platform::app_id = "celosui.notes";
	if (platform::runs_already()) // next to the clock maybe, its window shows now
		return 0;
	initialize::context();
	variables::title = { "celos", "Notes" };
	platform::resizable = true;
	platform::topmost = false;
	style::titlebar::buttons = true;
	variables::keep("light", &light);
	if (light)
		style::themes::set(style::themes::light);
	variables::keep("accent", &style::general::main_color); // the theme has one too
	variables::keep("new note", &new_note_keys);
	windows::keep_places();
	if (!platform::create("CelosUI notes", t_vec2(80.f, 80.f), t_vec2(600.f, 420.f)))
		return 1;
	initialize::fonts();

	while (platform::poll()) // shows the other windows, until the first one is closed
		ui::render(draw_notes);

	platform::destroy();
	initialize::destroy();
	return 0;
}
