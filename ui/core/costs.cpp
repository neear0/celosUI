#include "../ui.h"
#include <algorithm>

namespace costs = celosia::core::costs;

static std::vector<costs::t_frame> kept_frames;
static costs::t_frame now;       // the one that's being built
static double started = 0.0;     // its last step
static bool running = false;     // it was begun
static bool measured = false;    // platform::measure_gpu before, it's on while a frame is drawn
static int left_out = 0;         // since the last one that was kept
namespace {
	struct t_item { // and what's drawn from there on, up to the next one in the same list
		t_id node;
		const t_drawlist* list;
		int from;
		t_id looks;
	};
}
static std::vector<t_item> items, items_before;

static double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static float step() { // ms since the last one
	const double from = started;
	started = seconds();
	return (float)((started - from) * 1000.0);
}

void costs::count(bool on) {
	if (on == counting)
		return;
	counting = on;
	running = false;
	describing = left_out = 0;
	kept_frames.clear();
	kept_frames.shrink_to_fit();
}

const std::vector<costs::t_frame>& costs::frames() { return kept_frames; }

void costs::begin() {
	now = {};
	running = true;
	step();
}

void costs::describe() { describing = 2; }
void costs::item(t_id node) { items.push_back({ node, &last.surface->drawlist, last.surface->drawlist.vertices.size(), 0 }); }

static void find_different() { // the items of this frame that the one before had too, but with another look
	std::vector<std::pair<const t_drawlist*, int>> ends;
	for (auto item = items.rbegin(); item != items.rend(); ++item) {
		auto end = std::find_if(ends.begin(), ends.end(), [&](const auto& other) { return other.first == item->list; });
		if (end == ends.end())
			end = ends.insert(end, { item->list, item->list->vertices.size() });
		item->looks = hash_bytes(item->list->vertices.data() + item->from, (size_t)(end->second - item->from) * sizeof(t_vertex));
		end->second = item->from;
	}
	costs::different.clear();
	size_t at = 0; // they're mostly in the same order
	for (const t_item& item : items)
		for (size_t i = 0; i < items_before.size(); i++, at = at + 1 < items_before.size() ? at + 1 : 0)
			if (items_before[at].node == item.node) {
				if (items_before[at].looks != item.looks)
					costs::different.push_back(item.node);
				break;
			}
	std::swap(items, items_before);
	items.clear();
}

void costs::built() {
	now.build = step();
	now.at = ui::fixed_step > 0.f ? ui::time : started;
	if (describing > 0)
		find_different();
}

void costs::compared(bool changed, bool draws) {
	measured = std::exchange(platform::measure_gpu, true);
	now.compare = step();
	now.changed = changed;
	now.drawn = draws;
	if (draws)
		now.parts = changes::undrawn;
}

void costs::drawn() {
	platform::measure_gpu = measured;
	if (!std::exchange(running, false)) // it was already going when somebody asked
		return;
	if (now.drawn) {
		now.draw = step();
		now.gpu = platform::frame_stats.gpu_ms;
		for (const drawing::t_step& step : drawing::steps)
			(step.callback ? now.switches : now.draws)++;
		now.pixels = platform::frame_stats.drawn_pixels;
		now.copied = platform::frame_stats.copied_pixels;
	}
	if (describing > 0) {
		if (--describing == 0)
			items_before.clear();
		left_out++;
		return;
	}
	now.left_out = std::exchange(left_out, 0);
	if (kept_frames.size() >= most * 2)
		kept_frames.erase(kept_frames.begin(), kept_frames.begin() + most);
	kept_frames.push_back(now);
}

void costs::add_cause(float in) {
	const t_frame::t_cause cause = { because, because ? 0 : last.id, in };
	for (int i = 0; i < now.cause_count; i++)
		if (now.causes[i].what == cause.what && now.causes[i].item == cause.item) {
			now.causes[i].in = smaller(now.causes[i].in, in);
			return;
		}
	if (now.cause_count < t_frame::most_causes)
		now.causes[now.cause_count++] = cause;
}

static const celosia::ui::t_kept kept(costs::counting, costs::describing, costs::different, kept_frames, now, started, running, measured, left_out, items, items_before);
