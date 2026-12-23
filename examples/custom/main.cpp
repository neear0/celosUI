#include <ui/ui.h>

#ifdef _WIN32
#include <Windows.h>
#endif

// CelosUI with a look of its own, nothing in CelosUI is changed for it: a theme made from the dark one, a button that's
// different in one place, a toggle drawn by the app and widgets that are disabled

using namespace celosia;

static style::themes::t_theme amber_theme() {
	using style::t_tone;
	namespace tones = style::tones;
	style::themes::t_theme t = style::themes::dark; // what isn't set here stays as it is there
	t.name = "amber";
	t.background = ImColor(24, 18, 12);
	t.background_darker = ImColor(34, 26, 18);
	t.idle = ImColor(48, 37, 25);
	t.hovered = ImColor(74, 56, 36);
	t.held = ImColor(40, 30, 20);
	t.text = ImColor(255, 232, 200);

	t.button.fill = { t_tone(tones::accent).alpha(0.14f), t_tone(tones::accent).alpha(0.3f), tones::accent }; // outlined in the accent
	t.button.border = { t_tone(tones::accent).alpha(0.6f), tones::accent, tones::accent };
	t.button.text = t_tone(tones::accent).mix(tones::text, 0.4f);
	t.button.glow_size = 14.f;
	t.slider.track_height = 8.f;
	t.slider.knob_size = 7.f;
	t.slider.knob_size_held = 10.f;
	t.slider.knob = tones::text;
	t.slider.knob_border = tones::accent;
	t.checkbox.size = 1.4f;
	t.segmented.pill = t_tone(tones::accent).brightness(0.8f);
	t.groupbox.title_end = t_tone(tones::accent).brightness(0.6f);
	return t;
}

static void draw_toggle(const widgets::t_item& item) { // a lever in a box, where it is and how far it's on is worked out already
	const style::t_tone accent = style::tones::accent, text = style::tones::text;
	const float scale = style::scale, rounding = 3.f * scale;
	const ImRect& box = item.frame;
	item.drawlist->AddRect(box.Min, box.Max, accent.alpha(0.4f + 0.6f * ImMax(item.amount, item.hovered)), rounding, 0, 1.5f * scale);
	const float half = box.GetWidth() * 0.5f, x = box.Min.x + half * item.amount;
	item.drawlist->AddRectFilled(ImVec2(x + 3.f * scale, box.Min.y + 3.f * scale), ImVec2(x + half - 3.f * scale, box.Max.y - 3.f * scale), text.alpha(0.3f).mix(accent, item.amount).alpha(0.3f + 0.7f * item.amount), rounding);
	render::text::draw(item.drawlist, ImVec2(box.Max.x + 8.f * scale, box.GetCenter().y - render::text::size("a").y * 0.5f), text, item.label, render::text::label_end(item.label));
}

static void draw_window() {
	window::begin("custom", ImVec2(0.f, 0.f), ui::size);
	render::background();
	render::titlebar();
	render::groupbox::area(ImRect(ImVec2(0.f, style::titlebar::height), ui::size));

	static bool connected = true, sounds = true;
	static float volume = 60.f;
	static int quality = 1;
	const char* const qualities[] = { "Low", "High" };

	render::groupbox::begin("Connection");
	widgets::toggle("Connected", &connected);
	{
		widgets::disabled off(!connected); // everything up to the end of the scope
		widgets::button("Send");
		core::same_line(8.f * style::scale);
		style::scoped red(style::themes::active.button, [] { // and this one is red
			style::t_look::t_button look = style::themes::active.button;
			look.fill.idle = ImColor(150, 40, 30);
			look.fill.hovered = ImColor(200, 60, 45);
			look.text = ImColor(255, 255, 255);
			look.border.idle = look.border.hovered = look.glow = ImColor(255, 100, 80);
			return look;
		}());
		widgets::button("Disconnect all");
		widgets::segmented("Quality", &quality, qualities, IM_ARRAYSIZE(qualities));
	}
	render::groupbox::end();

	render::groupbox::begin("Sound");
	widgets::checkbox("Sounds", &sounds);
	widgets::disabled off(!sounds);
	widgets::slider_float("Volume", &volume, 0.f, 100.f, "%.0f");
	render::groupbox::end();
	window::end();
}

int main() {
#ifdef _WIN32
	SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32); // see examples/demo/main.cpp
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
	initialize::context();
	variables::title = { "cus", "tom" };
	style::general::main_color = ImColor(255, 176, 64);
	style::themes::set(amber_theme(), true); // without true the window eases into it
	style::drawing::toggle = draw_toggle;
	platform::resizable = true;
	platform::min_size = ImVec2(600.f, 420.f);
	if (!platform::create("CelosUI with a look of its own", ImVec2(0, 0), ui::size))
		return 1;
	initialize::fonts();

	while (platform::poll())
		ui::render(draw_window);

	platform::destroy();
	ImGui::DestroyContext();
	return 0;
}
