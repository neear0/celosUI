#include "viewer.h"
#include <ui/ui.h>
#include <ui/system/paths.h>

#include <algorithm>
#include <filesystem>

// all pictures of a folder, and one of them as large as there's room. it doesn't matter how many there are and how large they
// are: only the ones that show are read, as small as they show, and the window goes on meanwhile

using namespace celosia;
namespace pictures = resources::pictures;

static std::string folder;               // its name
static std::vector<widgets::t_file> all; // the pictures in it, or what was dropped
static int shown = -1;                   // the one that's shown large
static float width = 180.f;

static void open(const std::string& path) { // a folder, or a picture and the others in its folder
	std::error_code error; // it may not be readable, then there are none
	const std::filesystem::path at = path_of(path), in = std::filesystem::is_directory(at, error) ? at : at.parent_path();
	folder = utf8_of(in.filename());
	all.clear();
	for (const auto& entry : std::filesystem::directory_iterator(in, error))
		if (const std::string file = utf8_of(entry.path()); has_ending(file, pictures::endings))
			all.push_back({ .path = file, .name = utf8_of(entry.path().filename()) });
	std::sort(all.begin(), all.end(), [](const widgets::t_file& a, const widgets::t_file& b) { return a.name < b.name; });
	shown = -1;
	for (int i = 0; i < (int)all.size(); i++)
		if (path_of(all[i].path) == at)
			shown = i;
}

static void all_of_them() {
	const std::string title = (folder.empty() ? "Pictures" : folder) + "##all", about = std::to_string(all.size()) + " pictures";
	render::groupbox::begin(title.c_str(), folder.empty() ? "Drop a folder here, or a picture" : about.c_str(), render::groupbox::fullscreen);
	layout::column({ layout::fit(), layout::grow() },
		[] {
			layout::row({ layout::fit(), layout::grow() },
				[] { if (widgets::button("Open a folder...")) dialog::open_folder("folder"); },
				[] { widgets::slider_float("Size", &width, 60.f, 400.f, "%.0f"); });
		},
		[] {
			scroll_area::begin("pictures", core::available());
			widgets::list("Pictures", (int)all.size(), [](int i) {
				if (widgets::picture(all[i], { -FLT_MIN, width * 0.75f }, { .how = widgets::picture_fills, .button = true }))
					shown = i;
			}, { .min_width = width });
			scroll_area::end();
		});
	render::groupbox::end();
}

static void one_of_them() {
	const int count = (int)all.size();
	const auto beside = [count](int by) { return (shown + by + count) % count; };
	if (input::take(core::arrow(keys::left)))
		shown = beside(-1);
	if (input::take(core::arrow(keys::right)))
		shown = beside(1);

	const t_vec2 own = pictures::get(all[shown]).size;
	const std::string about = std::to_string((int)own.x) + " x " + std::to_string((int)own.y) + ", " + std::to_string(shown + 1) + " of " + std::to_string(count);
	render::groupbox::begin((all[shown].name + "##one").c_str(), about.c_str(), render::groupbox::fullscreen);
	const t_vec2 room = core::available();
	const bool closes = widgets::picture(all[shown], { -FLT_MIN, -FLT_MIN }, { .how = widgets::picture_inside, .button = true });
	for (const int by : { 1, -1 }) { // the ones the arrows go to are read already, so there's no waiting for them
		const t_vec2 size = pictures::get(all[beside(by)]).size * style::scale;
		pictures::get(all[beside(by)], pictures::fitting(size, smaller(size, room)) * ui::framebuffer_scale);
	}
	render::groupbox::end();
	if (closes || input::take(keys::escape))
		shown = -1;
}

void viewer() {
	variables::keep("size", &width); // what the user picked is there again the next time
	for (const std::string& path : platform::started_with()) // also when it's opened with a picture while it runs
		open(path);

	window::begin("pictures", t_vec2(0.f, 0.f), ui::size);
	render::background();
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	shown < 0 ? all_of_them() : one_of_them();
	for (const widgets::t_file& file : widgets::takes_files({ .endings = pictures::endings, .anywhere = true, .folders = true }))
		if (!file.path.empty())
			open(file.path);
		else { // out of a browser, it isn't on the computer
			all.insert(all.begin(), file);
			shown = 0;
		}
	for (const std::string& path : dialog::picked("folder"))
		open(path);
	window::end();
}
