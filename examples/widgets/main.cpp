#include <ui/ui.h>

#ifdef _WIN32
#include <windows.h>
#endif

// what opens over the window and what shows that something is going on: menus, dialogs, tooltips, toasts, suggestions,
// progress bars, tabs and icon buttons, and laying widgets out in rows

using namespace celosia;

static void files() {
	static bool hidden_files = false;
	static int file = 0;
	const char* const names[] = { "notes.txt", "picture.png", "music.flac" };

	render::groupbox::begin("Files", "Right-click one");
	if (widgets::button("File"))
		menu::open("file");
	if (menu::begin("file")) {
		if (menu::item("New", "Ctrl+N")) widgets::toast("Made a new file", widgets::toast_success);
		if (menu::sub("Recent")) {
			for (const char* name : names)
				if (menu::item(name)) widgets::toast(name);
			menu::end();
		}
		menu::separator();
		if (menu::item("Hidden files", nullptr, hidden_files)) hidden_files = !hidden_files;
		menu::item("Close", "Ctrl+W", false, false); // can't be used
		menu::end();
	}
	core::same_line();
	if (widgets::icon_button("\xE2\x9C\x8E##edit", "Write something")) widgets::toast("Nothing to write yet", widgets::toast_warning);

	for (int i = 0; i < count(names); i++) {
		core::push_id(i);
		widgets::text(names[i]);
		if (menu::context()) {
			if (menu::item("Open")) widgets::toast(names[i]);
			if (menu::item("Delete", "Del")) {
				file = i;
				dialog::open("Delete the file?");
			}
			menu::end();
		}
		core::pop_id();
	}
	if (dialog::confirm("Delete the file?", "It isn't really deleted, this is only an example. In a real one there would be no way back.", "Delete"))
		widgets::toast((std::string(names[file]) + " would be gone now").c_str(), widgets::toast_error);
	render::groupbox::end();
}

static void working() {
	static int tab = 0;
	const char* const tabs[] = { "Copying", "Waiting" };

	render::groupbox::begin("Working");
	widgets::underline_tabs("##tabs", &tab, tabs, count(tabs));
	if (tab == 0) {
		const float done = (float)fmod(ui::time * 0.1, 1.2);
		widgets::progress("Copying", smaller(done, 1.f));
		widgets::tooltip("Starts over once it's done");
	}
	else {
		widgets::progress("Nobody knows", -1.f);
		widgets::spinner("Waiting for the others");
	}
	// both follow windows' settings until they're set here
	bool calm = accessibility::less_motion, contrast = accessibility::more_contrast;
	if (widgets::toggle("Reduced motion", &calm)) accessibility::reduced_motion = calm ? accessibility::on : accessibility::off;
	if (widgets::toggle("High contrast", &contrast)) accessibility::high_contrast = contrast ? accessibility::on : accessibility::off;
	render::groupbox::end();
}

static void message_box() {
	static std::string message;
	static const struct { const char* name, * about; } all[] = {
		{ "/clear", "Forgets what was said" }, { "/close", "Closes the window" }, { "/compact", "Sums it up" },
		{ "/help", "What it can do" }, { "/history", "Everything from before" }, { "/settings", "Themes and fonts" },
	};

	const widgets::t_text_result typed = widgets::text_area("##message", &message, 1, { .hint = "Type / for a list", .enter_submits = true, .max_lines = 5 });
	std::vector<const char*> fitting, about;
	for (const auto& command : all)
		if (!typed.word.empty() && std::string_view(command.name).starts_with(typed.word)) {
			fitting.push_back(command.name);
			about.push_back(command.about);
		}
	if (const int picked = widgets::suggestions("Commands", fitting.data(), (int)fitting.size(), 8, about.data()); picked >= 0)
		widgets::complete(fitting[picked]);
	if (typed.submitted) {
		widgets::toast(message.c_str());
		message.clear();
	}
}

static void commands() {
	render::groupbox::begin("Commands", "", render::groupbox::two);
	layout::row({ layout::grow() }, message_box);
	widgets::paragraph("The list is there while something in it fits. Up and down go through it, enter picks one and escape hides it. The box gets taller with its text.");
	render::groupbox::end();
}

static void contact() {
	static std::string name, mail;
	static const char* const tags[] = { "Friends", "Family", "Work", "Music", "Sports", "Neighbours" };

	render::groupbox::begin("Contact", "Laid out in rows, resize the window");
	layout::row({ layout::fixed(50.f), layout::grow() }, [] { widgets::text("Name"); }, [] { widgets::text_box("##name", &name); });
	layout::row({ layout::fixed(50.f), layout::grow(), layout::fit() },
		[] { widgets::text("Mail"); },
		[] { widgets::text_box("##mail", &mail); },
		[] { if (widgets::button("Send")) widgets::toast("Sent, or so it says", widgets::toast_success); });
	layout::grid(90.f, count(tags), [](int i) { widgets::button(tags[i]); });
	render::groupbox::end();
}

static void draw_window() {
	window::begin("widgets", t_vec2(0.f, 0.f), ui::size);
	render::background();
	render::titlebar();
	const float half = whole(ui::size.x * 0.5f);
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), t_vec2(half, ui::size.y)));
	files();
	working();
	render::groupbox::area(t_rect(t_vec2(half, style::titlebar::height), ui::size));
	commands();
	contact();
	window::end();
}

int main() {
#ifdef _WIN32
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32); // see examples/demo/main.cpp
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
	initialize::context();
	variables::title = { "celos", "Widgets" };
	platform::resizable = true;
	platform::min_size = t_vec2(600.f, 420.f);
	style::titlebar::buttons = true;
	if (!platform::create("CelosUI widgets", t_vec2(0, 0), ui::size))
		return 1;
	initialize::fonts();

	while (platform::poll())
		ui::render(draw_window);

	platform::destroy();
	initialize::destroy();
	return 0;
}
