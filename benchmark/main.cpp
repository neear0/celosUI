#include "../examples/demo/demo.h"
#include "../examples/shaders/gallery.h"
#include "allocations.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <utility>
#ifdef _WIN32
#include <windows.h>
#include <process.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

// what a frame of the demo costs, in a few situations, always the same way: a fixed time step and scripted input, drawn
// off-screen. draw calls, copied and drawn pixels and allocations don't depend on the machine, CI checks them against limits.txt.
// most scenes draw all of every frame, which is what the first one of a window takes. in an app only what changed is drawn after
// that, the ones that say "in parts" do the same
//
//   celosui_benchmark                    a table
//   celosui_benchmark --window           the same in a real window, with what asking the window system costs. leave the mouse alone
//   celosui_benchmark --start            how long the demo takes from being started to its first frame, in a window
//   celosui_benchmark --check limits.txt fails when a count went over its limit
//   celosui_benchmark --save limits.txt  writes the counts as the new limits
//   celosui_benchmark --capture dir      saves a picture of each scene, to compare before and after a change
//   celosui_benchmark --frames n         how many frames to measure, 60 without it
//   celosui_benchmark --shaders          how long each shader takes the gpu to cover the window once, with its default parameters
//   celosui_benchmark --cpu              leaves out drawing, for machines without a gpu

using namespace celosia;
using t_clock = std::chrono::steady_clock;

static double ms(t_clock::time_point from, t_clock::time_point to) {
	return std::chrono::duration<double, std::milli>(to - from).count();
}

static double median(std::vector<double> values) {
	if (values.empty())
		return 0.0;
	std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
	return values[values.size() / 2];
}

static void long_list() { // the window with one groupbox of 20,000 items, nearly all of them scrolled out of view
	window::begin("long list", t_vec2(0.f, 0.f), ui::size);
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	render::groupbox::begin("20,000 rows", "", render::groupbox::fullscreen);
	static bool on = false;
	for (int i = 0; i < 20000; i++) {
		core::push_id(i);
		widgets::checkbox("Row", &on);
		core::pop_id();
	}
	render::groupbox::end();
	window::end();
}

static void list() { // the same with widgets::list(), and five times the rows
	window::begin("list", t_vec2(0.f, 0.f), ui::size);
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	render::groupbox::begin("100,000 rows", "", render::groupbox::fullscreen);
	static bool on = false;
	widgets::list("Rows", 100000, [](int) { widgets::checkbox("Row", &on); });
	render::groupbox::end();
	window::end();
}

static void typing() { // near the start of a megabyte
	static std::string text;
	while (text.size() < 1 << 20)
		text += text.size() % 400 < 380 ? "a few words " : "and a line of its own.\n";
	window::begin("typing", t_vec2(0.f, 0.f), ui::size);
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	render::groupbox::begin("A megabyte of text", "", render::groupbox::fullscreen);
	widgets::text_area("##text", &text, 20);
	render::groupbox::end();
	window::end();
}

static const std::string_view answer = R"(## What a frame waits for

Your loop calls `vkAcquireNextImageKHR()` **before** it reads the input, so what's typed is always *one frame old*. See [the specification](https://registry.khronos.org/vulkan/specs/latest/man/html/VK_KHR_present_wait.html):

1. The image is acquired, which can block
2. Input is read **after** that wait, but
   - the fence of the frame before is waited for again
   - and `FIFO` queues up to three images

```cpp
void frame() {
    vkWaitForPresentKHR(device, swapchain, last_id, 16'000'000);
    glfwPollEvents();   // this is as new as it gets
    present(++last_id);
}
```

> **Note:** measure it on a real display.

| Present mode | Latency | Tearing |
|:-------------|:-------:|--------:|
| `FIFO`       | 49 ms   | no      |
| `IMMEDIATE`  | 5 ms    | yes     |

- [x] Move the wait
- [ ] Turn off ~~vsync~~ *variable refresh rate*

)";
static int came_in = 0; // letters of the last one
static void answers() { // a thousand of them, the last one is long and still being written
	static std::string text;
	while (text.size() < 1 << 17)
		text += answer;
	window::begin("answers", t_vec2(0.f, 0.f), ui::size);
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	render::groupbox::begin("An answer that's being written", "", render::groupbox::fullscreen);
	widgets::list("Messages", 1000, [&](int i) {
		if (i < 999)
			widgets::markdown("Answer", answer);
		else
			widgets::markdown("Answer", std::string_view(text).substr(0, text.size() - 2000 + came_in), { .growing = true });
	}, { .follow = true });
	render::groupbox::end();
	window::end();
}

static void chat() { // ten thousand messages. each has what was done for it and a question with a change in a file of 1,000 lines
	static std::string before, after;
	for (int i = (int)std::count(before.begin(), before.end(), '\n'); i < 1000; i++) {
		const std::string line = "    row[" + std::to_string(i) + "] = read(file, " + std::to_string(i * 7919 % 1000) + "); // in any order\n";
		before += line;
		if (i % 100 != 98)
			after += i % 100 == 97 ? "    skip(file, row[" + std::to_string(i) + "]); // in any order\n" : line;
	}
	window::begin("chat", t_vec2(0.f, 0.f), ui::size);
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	render::groupbox::begin("10,000 messages", "", render::groupbox::fullscreen);
	widgets::list("Messages", 10000, [&](int i) {
		layout::row({ layout::grow(), layout::fit(0.f, 520.f) }, [] {}, [] { widgets::card([] { widgets::markdown("Message", "Can the rows come in *any* order?"); }); });
		widgets::fold("Searched", { .state = widgets::fold_done, .about = "read(file", .value = "0.1 s" }, [&] { widgets::code("##found", before); });
		widgets::fold("Read", { .state = widgets::fold_done, .about = "src/rows.cpp", .value = "1,000 lines", .open = true }, [&] { widgets::code("rows.cpp", before, { .numbers = true, .max_lines = 4 }); });
		widgets::ask("Change src/rows.cpp?", { "Allow", "Always allow", "Deny" }, [&] { widgets::diff("src/rows.cpp", before, after, { .max_lines = 8 }); });
		if (i == 9999)
			widgets::markdown("Answer", answer.substr(0, came_in), { .growing = true });
	}, { .follow = true });
	render::groupbox::end();
	window::end();
}

static void photos() { // four thousand, though only forty of them are different
	static const std::vector<widgets::t_file> all = [] {
		std::vector<widgets::t_file> out(40);
		for (int n = 0; n < (int)out.size(); n++) {
			std::vector<unsigned char> rgba;
			for (int i = 0; i < 480 * 320; i++)
				for (const int c : { i % 480 / 2, i / 480 / 2, n * 6, 255 })
					rgba.push_back((unsigned char)c);
			out[n] = { .name = "photo " + std::to_string(n + 1), .contents = resources::images::png(rgba, 480, 320) };
		}
		return out;
	}();
	window::begin("photos", t_vec2(0.f, 0.f), ui::size);
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	render::groupbox::begin("4,000 photos", "", render::groupbox::fullscreen);
	widgets::list("Photos", 4000, [&](int i) { widgets::picture(all[i % all.size()], { -FLT_MIN, 100.f }, { .how = widgets::picture_fills, .button = true }); }, { .min_width = 130.f });
	render::groupbox::end();
	window::end();
}

static void table() { // a million rows, sorted and searched
	struct t_file { std::string name; int64_t size; int days; bool star; };
	static std::vector<t_file> files = [] {
		std::vector<t_file> out;
		for (int i = 0; i < 1000000; i++)
			out.push_back({ "file " + std::to_string(i), (int64_t)i * 7919 % 1000003, i % 3000, i % 7 == 0 });
		return out;
	}();
	static std::string columns = "\"Size\" down";
	static widgets::t_picked_rows picked;
	window::begin("table", t_vec2(0.f, 0.f), ui::size);
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	render::groupbox::begin("A million rows", "", render::groupbox::fullscreen);
	const style::scoped at_once(widgets::table_reads, 10.f); // what's measured is a frame after that
	widgets::table("Files", files, {
		{ "Name", &t_file::name, { .key = true } },
		{ "Size", &t_file::size, { .unit = " bytes" } },
		{ "Days", &t_file::days, { .faint = true } },
		{ "Star", &t_file::star },
	}, { .picked = &picked, .find = "file 9", .columns = &columns });
	render::groupbox::end();
	window::end();
}

static void in_order() { // ten thousand rows that can be put in another order
	static std::vector<std::string> rows = [] {
		std::vector<std::string> out;
		for (int i = 0; i < 10000; i++)
			out.push_back("Row " + std::to_string(i));
		return out;
	}();
	window::begin("in order", t_vec2(0.f, 0.f), ui::size);
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	render::groupbox::begin("10,000 rows", "", render::groupbox::fullscreen);
	widgets::list("Rows", &rows, [](std::string& row) { widgets::card([&] { widgets::text(row.c_str()); }); });
	render::groupbox::end();
	window::end();
}

struct t_scene {
	const char* name;
	void (*window)();
	const char* tab;                 // of the demo
	std::function<void(int)> input;  // before frame n, counted from the scene's first
	const style::themes::t_theme* theme = &style::themes::dark;
	bool parts = false;              // only what changed is drawn, see core/changes.cpp
	bool from_right = false;         // ui::right_to_left
};

static void click(int frame, int at, t_vec2 pos) { // moves there and clicks, over a few frames
	if (frame == at) input::add_mouse_pos(pos);
	if (frame == at + 2) input::add_mouse_button(input::left, true);
	if (frame == at + 3) input::add_mouse_button(input::left, false);
}

static void hover(int frame) { input::add_mouse_pos(core::in_window(t_vec2(215.f, 200.f + 80.f * sinf(frame * 0.2f)))); } // up and down the buttons
static void hover_and_scroll(int frame) {
	hover(frame);
	if (frame % 10 == 0)
		input::add_wheel(frame % 80 < 40 ? -1.f : 1.f);
}

static void scroll(int frame) {
	input::add_mouse_pos(t_vec2(400.f, 300.f));
	input::add_wheel(frame % 120 < 60 ? -3.f : 3.f);
}

static void type(int frame) { // a letter, and then undoing it
	click(frame, 5, t_vec2(400.f, 300.f));
	if (frame > 20 && frame % 2 == 0)
		input::add_char('a');
	else if (frame > 20)
		for (const bool down : { true, false }) {
			input::add_key(keys::control, down);
			input::add_key('Z', down);
		}
}

static void drag(int frame) { // takes one along, up and down over the others
	input::add_mouse_pos(t_vec2(300.f, 250.f) + (frame > 10 ? t_vec2(20.f, 80.f * sinf(frame * 0.2f)) : t_vec2()));
	if (frame == 10)
		input::add_mouse_button(input::left, true);
}

static style::themes::t_theme still; // the dark one without the moving background, which would change all of the window

static const std::vector<t_scene> scenes = {
	{ "widgets", demo::window, "Widgets", [](int) {} },
	{ "appearance", demo::window, "Appearance", [](int) {} },
	{ "moving", demo::window, "Widgets", hover_and_scroll },
	{ "combo open", demo::window, "Widgets", [](int frame) { click(frame, 5, t_vec2(260.f, 390.f)); } },
	{ "20,000 rows", long_list, "", [](int) {} },
	{ "shaders", gallery::window, "", [](int) { input::add_mouse_pos(t_vec2(120.f, 420.f)); } },
	{ "list", list, "", scroll },
	{ "typing", typing, "", type },
	{ "flat", demo::window, "Widgets", [](int) {}, &style::themes::graphite }, // the first one without any of the effects
	{ "in parts, flat", demo::window, "Widgets", hover, &style::themes::graphite, true },
	{ "in parts, glass", demo::window, "Widgets", hover, &still, true },
	{ "in parts, typing", typing, "", type, &style::themes::graphite, true },
	{ "from the right", demo::window, "Widgets", hover_and_scroll, &style::themes::dark, false, true }, // "moving", mirrored
	{ "answer", answers, "", [](int frame) { came_in = frame % 100 * 6; } }, // with six letters a frame
	{ "chat", chat, "", [](int frame) { came_in = frame % 100 * 6; } },
	{ "photos", photos, "", scroll },
	{ "table", table, "", scroll },
	{ "dragging", in_order, "", drag },
};

struct t_result {
	std::string name;
	double poll = 0.0, build = 0.0, compare = 0.0, submit = 0.0, gpu = 0.0; // medians in ms
	int draws = 0, switches = 0, copied = 0, drawn = 0, allocations = 0; // the most in a frame, copied and drawn in thousands of pixels
};

static void reset_input() { // nothing held, the mouse nowhere, no popup open
	input::add_focus(false);
	input::add_focus(true);
	core::close_popups(0);
}

static t_result run(const t_scene& scene, int frames, bool draw, const std::string& capture_dir) {
	t_result result;
	result.name = scene.name;
	std::vector<double> poll, build, compare, submit, gpu;
	ui::tab_active = ui::tab_current = scene.tab;
	style::themes::set(*scene.theme, true);
	ui::right_to_left = scene.from_right;
	reset_input();

	const int settle = 240; // animations end, buffers reach the size they need
	for (int frame = 0; frame < settle + frames; frame++) {
		const bool measured = frame >= settle;
		scene.input(frame);

		allocations::start();
		const t_clock::time_point start = t_clock::now();
		platform::poll();
		const t_clock::time_point polled = t_clock::now();
		ui::build(scene.window);
		const t_clock::time_point built = t_clock::now();
		core::changes::find(); // from here on it's what ui::show() does, a step at a time
		const t_clock::time_point compared = t_clock::now();
		const int allocated = allocations::stop();
		if (!scene.parts)
			core::changes::undrawn.whole = true;
		if ((measured || frame > settle - 5) && !core::changes::undrawn.empty()) { // the gpu's time comes in a few frames late
			if (draw)
				platform::present();
			else
				core::drawing::plan(core::draw_data(), core::changes::to_draw()); // for the counts
			core::changes::undrawn.clear();
		}
		const t_clock::time_point presented = t_clock::now();
		if (!measured)
			continue;

		poll.push_back(ms(start, polled));
		build.push_back(ms(polled, built));
		compare.push_back(ms(built, compared));
		submit.push_back(ms(compared, presented));
		gpu.push_back(platform::frame_stats.gpu_ms);
		int draws = 0, switches = 0;
		for (const core::drawing::t_step& step : core::drawing::steps)
			(step.callback ? switches : draws)++;
		result.draws = larger(result.draws, draws);
		result.switches = larger(result.switches, switches);
		result.copied = larger(result.copied, platform::frame_stats.copied_pixels / 1000);
		result.drawn = larger(result.drawn, platform::frame_stats.drawn_pixels / 1000);
		result.allocations = larger(result.allocations, allocated);
	}
	result.poll = median(poll);
	result.build = median(build);
	result.compare = median(compare);
	result.submit = median(submit);
	result.gpu = median(gpu);
	if (!capture_dir.empty()) {
		std::string file = scene.name;
		std::replace(file.begin(), file.end(), ' ', '_');
		std::erase(file, ',');
		if (!resources::images::save(capture_dir + "/" + file + ".png", platform::capture(), (int)ui::size.x, (int)ui::size.y))
			fprintf(stderr, "couldn't save %s/%s.png\n", capture_dir.c_str(), file.c_str());
	}
	return result;
}

static const effects::t_shader* covering = nullptr; // what cover() draws

static void cover() {
	window::begin("cover", t_vec2(0.f, 0.f), ui::size);
	core::drawlist()->fill_rect(t_vec2(0.f, 0.f), ui::size, style::themes::active.background_darker);
	if (covering && covering->make) {
		effects::t_fill fill(*covering);
		for (t_texture& image : fill.image)
			if (!image)
				image = resources::images::get("test").texture;
		effects::draw(core::drawlist(), t_vec2(0.f, 0.f), ui::size, fill);
	}
	else if (covering && !strcmp(covering->name, "blur")) // more than its shader, most of it runs before that
		effects::blur(core::drawlist(), t_vec2(0.f, 0.f), ui::size, t_color(0.5f, 0.5f, 0.5f, 0.5f), 0.f, 10.f);
	else if (covering) {
		effects::t_constants look = {};
		look.color_a = look.color_b = look.color_c = t_vec4(0.5f, 0.5f, 0.5f, 0.5f);
		look.params = t_vec4(0.f, 10.f, 0.5f, 0.f);
		effects::draw(core::drawlist(), *covering, t_vec2(0.f, 0.f), ui::size, look);
	}
	window::end();
}

static void shader_costs(int frames) {
	const auto cost = [&](const effects::t_shader* shader) {
		covering = shader;
		std::vector<double> times;
		for (int frame = 0; frame < frames + 5; frame++) { // the times come in a few frames late
			platform::poll();
			ui::build(cover);
			platform::present();
			if (frame >= 5)
				times.push_back(platform::frame_stats.gpu_ms);
		}
		return median(times);
	};
	const double empty = cost(nullptr);
	std::vector<std::pair<double, const effects::t_shader*>> costs;
	for (const effects::t_shader* shader : effects::all())
		costs.push_back({ larger(cost(shader) - empty, 0.0), shader });
	std::sort(costs.begin(), costs.end(), std::greater<>());
	printf("%-12s %9s   covering %.0fx%.0f once\n", "", "gpu ms", ui::size.x, ui::size.y);
	for (const auto& [ms, shader] : costs)
		printf("%-12s %9.3f   %s%s%s%s\n", shader->name, ms, shader->uses & effects::uses_time ? "moves " : "", shader->uses & effects::uses_mouse ? "follows the mouse " : "",
			shader->uses & effects::uses_image ? "has an image " : "", shader->uses & effects::uses_backdrop ? "copies what's behind it" : "");
}

static constexpr const char* counted[] = { "draw calls", "shader switches", "thousand copied pixels", "thousand drawn pixels", "allocations" };
static std::vector<int> counts(const t_result& r) { return { r.draws, r.switches, r.copied, r.drawn, r.allocations }; }

static bool check(const std::vector<t_result>& results, const std::string& path) { // a line per scene: its counts and its name
	std::ifstream file(path);
	if (!file) {
		fprintf(stderr, "couldn't read %s\n", path.c_str());
		return false;
	}
	bool ok = true;
	size_t found = 0;
	std::string line;
	while (std::getline(file, line)) {
		if (line.empty() || line[0] == '#')
			continue;
		std::istringstream in(line);
		int limits[std::size(counted)];
		std::string name;
		for (int& limit : limits)
			in >> limit;
		std::getline(in >> std::ws, name);
		const auto result = std::find_if(results.begin(), results.end(), [&](const t_result& r) { return r.name == name; });
		if (!in || result == results.end()) {
			fprintf(stderr, "%s: there's no scene for \"%s\"\n", path.c_str(), line.c_str());
			ok = false;
			continue;
		}
		found++;
		for (size_t i = 0; i < std::size(counted); i++) {
			const int count = counts(*result)[i];
			if (count > limits[i]) {
				printf("%s: %d %s a frame, the limit is %d\n", name.c_str(), count, counted[i], limits[i]);
				ok = false;
			}
			else if (count < limits[i])
				printf("%s: %d %s a frame, down from %d. --save makes it the new limit\n", name.c_str(), count, counted[i], limits[i]);
		}
	}
	if (found != results.size()) {
		fprintf(stderr, "%s doesn't have every scene, --save writes them\n", path.c_str());
		ok = false;
	}
	return ok;
}

static bool save(const std::vector<t_result>& results, const std::string& path) {
	std::ofstream file(path);
	file << "# the most a frame of each scene may take: draw calls, shader switches, thousands of pixels copied and drawn, allocations. see main.cpp\n";
	for (const t_result& r : results) {
		for (const int count : counts(r))
			file << count << ' ';
		file << r.name << '\n';
	}
	return (bool)file;
}

struct t_start { // in ms
	double program = 0.0, window = 0.0, build = 0.0, show = 0.0;
	double all() const { return program + window + build + show; }
};

static std::filesystem::path start_file() { return std::filesystem::temp_directory_path() / "celosui_start.txt"; }

static int first_frame(t_clock::time_point started) { // what the demo and ui::run() do, in a program of its own that start_costs() starts
	t_start times;
	t_clock::time_point last = started;
	const auto step = [&last] {
		const t_clock::time_point before = std::exchange(last, t_clock::now());
		return ms(before, last);
	};
	times.program = step();
	demo::images();
	initialize::fonts();
	if (!platform::create("CelosUI benchmark", platform::in_the_middle, ui::size))
		return 1;
	times.window = step();
	platform::poll();
	ui::build(demo::window);
	times.build = step();
	ui::show();
	times.show = step();
	std::ofstream(start_file()) << times.program << ' ' << times.window << ' ' << times.build << ' ' << times.show;
	platform::destroy();
	initialize::destroy();
	return 0;
}

static bool start_again(const char* program) { // with --first and the time, waits for it
	const std::string time = std::to_string(t_clock::now().time_since_epoch().count());
#ifdef _WIN32
	return _spawnl(_P_WAIT, program, "celosui_benchmark", "--first", time.c_str(), nullptr) == 0;
#else
	const char* const arguments[] = { program, "--first", time.c_str(), nullptr };
	pid_t child;
	int status = 1;
	return !posix_spawnp(&child, program, nullptr, nullptr, (char* const*)arguments, environ) && waitpid(child, &status, 0) == child && status == 0;
#endif
}

static int start_costs(const char* program) {
	std::vector<t_start> times;
	for (int i = 0; i < 11; i++) {
		t_start& t = times.emplace_back();
		if (!start_again(program) || !(std::ifstream(start_file()) >> t.program >> t.window >> t.build >> t.show)) {
			fprintf(stderr, "the demo didn't start\n");
			return 1;
		}
	}
	std::filesystem::remove(start_file());
	std::sort(times.begin(), times.end(), [](const t_start& a, const t_start& b) { return a.all() < b.all(); });
	const t_start& t = times[times.size() / 2];
	printf("%.1f ms from being started to the first frame, the middle one of %d times (%.1f to %.1f)\n", t.all(), (int)times.size(), times.front().all(), times.back().all());
	printf("%9.1f until main()\n%9.1f the window and the graphics device\n%9.1f building the frame\n%9.1f drawing it and showing the window\n", t.program, t.window, t.build, t.show);
	return 0;
}

int main(int argc, char** argv) {
	bool windowed = false, draw = true, shaders = false;
	t_clock::time_point started; // by start_again()
	int frames = 60;
	std::string check_path, save_path, capture_dir;
	for (int i = 1; i < argc; i++) {
		const std::string arg = argv[i];
		const char* value = i + 1 < argc ? argv[i + 1] : nullptr;
		if (arg == "--start") return start_costs(argv[0]);
		else if (arg == "--first" && value) { started = t_clock::time_point(t_clock::duration(atoll(value))); i++; }
		else if (arg == "--window") windowed = true;
		else if (arg == "--shaders") shaders = true;
		else if (arg == "--cpu") draw = false;
		else if (arg == "--frames" && value) { frames = larger(1, atoi(value)); i++; }
		else if (arg == "--check" && value) { check_path = value; i++; }
		else if (arg == "--save" && value) { save_path = value; i++; }
		else if (arg == "--capture" && value) { capture_dir = value; i++; }
		else {
			fprintf(stderr, "celosui_benchmark [--start] [--window] [--shaders] [--cpu] [--frames n] [--check file] [--save file] [--capture dir]\n");
			return 2;
		}
	}
	if (!draw && (!check_path.empty() || !save_path.empty() || !capture_dir.empty())) {
		fprintf(stderr, "--cpu draws nothing, there's nothing to check or capture\n");
		return 2;
	}

#ifdef _WIN32
	SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
#endif
	if (started != t_clock::time_point())
		return first_frame(started);
	if (!(windowed ? platform::create("CelosUI benchmark", t_vec2(0, 0), ui::size) : platform::create_offscreen(ui::size)))
		return 1;
	initialize::fonts();
	demo::images();
	ui::fixed_step = 1.f / 60.f;
	platform::measure_gpu = draw;
	if (shaders) {
		shader_costs(frames);
		platform::destroy();
		initialize::destroy();
		return 0;
	}
	still = style::themes::dark;
	still.effects.background = 0.f;
	std::vector<t_result> results;
	printf("%-16s %9s %9s %10s %9s %9s | %6s %8s %8s %8s %7s\n", "", "poll ms", "build ms", "compare ms", "submit ms", "gpu ms", "draws", "switches", "copied k", "drawn k", "allocs");
	for (const t_scene& scene : scenes) {
		const t_result& r = results.emplace_back(run(scene, frames, draw, capture_dir));
		printf("%-16s %9.3f %9.3f %10.3f %9.3f %9.3f | %6d %8d %8d %8d %7d\n", r.name.c_str(), r.poll, r.build, r.compare, r.submit, r.gpu, r.draws, r.switches, r.copied, r.drawn, r.allocations);
		fflush(stdout);
	}
	printf("\ntimes are medians of %d frames, counts the most in one. allocations are %s's, without drawing\n", frames, allocations::counted);

	int code = 0;
	if (!check_path.empty())
		code = check(results, check_path) ? 0 : 1;
	if (!save_path.empty() && !save(results, save_path)) {
		fprintf(stderr, "couldn't write %s\n", save_path.c_str());
		code = 1;
	}
	platform::destroy();
	initialize::destroy();
	return code;
}
