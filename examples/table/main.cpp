#include <ui/ui.h>

#include <algorithm>

// a table with a million rows. only the ones that show are drawn, and sorting or searching all of them goes on next to the frames.
// how the user has the columns is kept in the settings

using namespace celosia;

struct t_file {
	std::string name;
	const char* kind;
	int64_t size; // in bytes
	int days;     // since it was changed
	bool star = false;
};
static std::vector<t_file> files;
static widgets::t_picked_rows picked;
static std::string find, columns;

static void make(int count) { // they're made up
	static const char* const first[] = { "old", "new", "red", "last", "tiny", "blue", "cold", "warm", "next", "calm", "wide", "late" };
	static const char* const second[] = { "sun", "hill", "lake", "bird", "song", "list", "plan", "tree", "note", "ship", "road", "game" };
	static const struct { const char* ending, * kind; } kinds[] = { { ".png", "Picture" }, { ".txt", "Text" }, { ".mp4", "Video" }, { ".flac", "Music" }, { ".cpp", "Code" } };
	uint32_t dice = 1;
	const auto roll = [&dice](int sides) {
		dice ^= dice << 13, dice ^= dice >> 17, dice ^= dice << 5;
		return (int)(dice % sides);
	};
	files.reserve(count);
	for (int i = 0; i < count; i++) {
		const auto& kind = kinds[roll((int)std::size(kinds))];
		files.push_back({ std::string(first[roll(12)]) + " " + second[roll(12)] + " " + std::to_string(i + 1) + kind.ending, kind.kind, 1ll << roll(32), roll(3000) });
		files.back().size += roll(1000);
	}
}

static std::string size_text(int64_t bytes) {
	static const char* const units[] = { "bytes", "KB", "MB", "GB" };
	double size = (double)bytes;
	int unit = 0;
	for (; size >= 1000.0 && unit < 3; unit++)
		size /= 1000.0;
	char text[32];
	snprintf(text, sizeof(text), unit > 0 && size < 100.0 ? "%.1f %s" : "%.0f %s", size, units[unit]);
	return text;
}

static std::string days_text(int days) { return days == 0 ? "today" : days == 1 ? "yesterday" : std::to_string(days) + " days ago"; }

static void draw_window() {
	variables::keep("columns", &columns);
	window::begin("table", t_vec2(0.f, 0.f), ui::size);
	render::background();
	render::titlebar();
	render::groupbox::area(t_rect(t_vec2(0.f, style::titlebar::height), ui::size));
	const std::string title = std::to_string(files.size()) + " files###all"; // that's its id, the number changes
	render::groupbox::begin(title.c_str(), "None of them are real", render::groupbox::fullscreen);
	widgets::text_box("##find", &find, { .hint = "Find by name, kind or size", .width = -FLT_MIN });

	const widgets::t_table_result table = widgets::table("Files", files, {
		{ "Name", &t_file::name, { .key = true } },
		{ "Kind", &t_file::kind, { .width = layout::fixed(80.f), .faint = true } },
		{ "Size", [](const t_file& file) { return size_text(file.size); }, { .by = &t_file::size, .width = layout::fixed(90.f), .align = 1.f } },
		{ "Changed", [](const t_file& file) { return days_text(file.days); }, { .by = &t_file::days, .width = layout::fixed(120.f), .align = 1.f } },
		{ "Star", [](t_file& file) { widgets::toggle("##star", &file.star); }, { .by = &t_file::star, .width = layout::fixed(60.f) } },
	}, { .picked = &picked, .find = find, .columns = &columns, .height = -32.f, .empty = "All of them are gone" });
	const auto delete_picked = [] {
		std::erase_if(files, [](const t_file& file) { return picked.has((int)(&file - files.data())); });
		picked.clear();
	};
	if (menu::context("file")) {
		if (menu::item("Star"))
			for (const int row : picked.all())
				files[row].star = true;
		menu::separator();
		if (menu::item(picked.count() == 1 ? "Delete" : "Delete all of them", "Del"))
			delete_picked();
		menu::end();
	}
	if (picked.count() > 0 && input::shortcut("Del"))
		delete_picked();
	if (table.opened >= 0)
		widgets::toast(files[table.opened].name.c_str(), widgets::toast_info, 3.f, "It would open now");

	core::costs::count(true);
	char text[100];
	snprintf(text, sizeof(text), "%d found, %d picked. Building a frame takes %.2f ms", table.count, picked.count(), core::costs::frames().empty() ? 0.f : core::costs::frames().back().build);
	widgets::text(text);
	render::groupbox::end();
	window::end();
}

int main() {
	variables::title = { "celos", "Table" };
	platform::resizable = true;
	platform::min_size = t_vec2(500.f, 300.f);
	style::titlebar::buttons = true;
	make(1000000);
	return ui::run("CelosUI table", draw_window);
}
