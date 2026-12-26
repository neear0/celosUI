#include "../ui.h"
#include <algorithm>
#include <tuple>
#include <unordered_set>
#include <utility>

// the state behind core.h. the layout follows the rules ImGui's had (where a line ends, how text on a line lines up,
// what gets rounded to whole pixels) so items land where they did

using celosia::core::t_surface;

static t_draw_frame& shared = t_drawlist::frame; // what every draw list needs to know
static t_draw_data data;
static std::unordered_map<t_id, std::unique_ptr<t_surface>> surfaces;
struct t_seen { // a surface while a frame is built that nobody sees
	t_surface* surface;
	celosia::core::t_surface_place place;
	t_drawlist drawlist; // the one that shows. in between it's the last one that didn't, for its memory
};
static std::vector<t_seen> seen;
static std::vector<t_surface*> stack;              // surfaces being filled, the current one last
static std::vector<t_surface*> roots, roots_last;  // windows and popups in the order they were begun, this frame and last
static int frame_count = 0;
static t_typeface* default_font = nullptr;
static std::unordered_map<t_id, uint64_t> values; // see keep()

// a ui from the right, see core.h. shared.turned while something in it stays from the left
static bool from_right = false;  // this frame's ui::right_to_left
static float width = 0.f;        // the window's, x is width - x in it then

static t_id active_id = 0;    // the item being held
static bool active_alive = false; // it was there this frame
static int active_frame = -1;     // the frame it was clicked
static int active_flags = 0;      // what button() was told of it
static t_id hovered_id = 0;   // the first item to be hovered this frame, the ones after it under the mouse aren't
static t_id text_clicked = 0; // the text box of a right click in this frame
static t_surface* hovered = nullptr;      // the surface under the mouse, from where they were last frame
static t_id wheel_target = 0;          // the surface the mouse wheel scrolls
static struct { t_id id = 0; double until = -1.0; t_vec2 mouse; } scrolled; // the last one it was. it stays that for as long as the wheel goes on turning, also when others come by under the mouse
static t_id scrolled_to_side = 0;       // what's in that one went to the side last
static const t_id void_id = ~0u;       // held: a click that landed on no item, nothing hovers until it's let go

struct t_popup {
	t_id id;
	int open_frame;
	int begin_frame = -1;
	t_id opener = 0;    // the item it was opened from, the keyboard goes back to it when it closes
	bool keyboard = false; // opened with the keyboard, which then goes into it
	bool modal = false;
	bool typing = false;   // into the opener, that goes on once it closes
};
static std::vector<t_popup> popups; // open ones, the top one last
static int popup_depth = 0;         // popups being drawn

struct t_focusable {
	t_id id;
	t_rect rect;
	t_surface* surface;
	int level; // the popup level it's in, 0 outside of popups
	bool text; // item_text
	bool passed_over;
};
static std::vector<t_focusable> focusables; // this frame's items the keyboard can go to, in the order they were drawn
static t_id focus_id = 0;       // the item the keyboard is on
static int focus_from = -1;        // where it was among the last frame's
static int focus_level = 0;        // the popup level it's in
static bool focus_visible = false; // a key put it there, the ring shows
static t_id focus_default = 0;  // default_focus() this frame
static int focus_default_level = 0;
static t_id focus_next = 0;     // focus()
static t_id activate_id = 0;    // enter or space was pressed on it, its button() is pressed this frame
static t_id pressed_id = 0;     // what button() said was pressed this frame
static bool pressed_by_key = false;
static t_id edit_id = 0;        // the item being typed into, the keyboard is on it
static t_rect edit_cursor;         // text_cursor() this frame
static bool edit_cursor_set = false;
static std::array<size_t, 3> last_place{}; // of the keyboard at the last frame's end: focus_id, edit_id and how many popups there were
static bool take_next = false;      // take_keys()
static std::vector<int> taken;
static std::array<bool, 256> keys_taken{}; // focus_key() took them this frame, they don't move the keyboard and don't press what it's on
static t_id paging = 0;          // the surface that page down and the like sent on, the keyboard goes to what's going to be at paged_to
static t_vec2 paged_to;             // in the window, once it's there

#ifdef CELOSUI_DEBUG
static std::unordered_set<t_id> ids_added;                // this frame's items
static std::unordered_map<t_id, std::string> id_labels;   // what ids were made from, to name them in the log
static std::unordered_set<t_id> ids_logged;
#endif

static t_rect flipped(const t_rect& rect, float about) { return t_rect(about - rect.max.x, rect.min.y, about - rect.min.x, rect.max.y); }
static t_rect in_ui(const t_rect& rect) { return shared.turned ? flipped(rect, shared.turned_about) : rect; } // from where something is being added to where it is in the ui, it's the same back
static t_rect clip_in_ui(const t_surface* s) { return s->from_left ? flipped(s->clip, s->about) : s->clip; }
static bool shows_in(const t_rect& rect, const t_surface* s) { return shared.turned == s->from_left ? rect.overlaps(s->clip) : in_ui(rect).overlaps(clip_in_ui(s)); } // both are turned about the same place, or neither is

static t_vec2 window_to_ui(t_vec2 pos) { // the pixel right of there is the one left of it then, so it can't be right on the edge
	return from_right && pos.x != -FLT_MAX ? t_vec2(std::nextafter(width - pos.x, -FLT_MAX), pos.y) : pos;
}
static t_vec2 mouse_in_ui() { return window_to_ui(celosia::input::mouse_in_window()); }

bool celosia::core::mirrored() { return from_right && !shared.turned; }
int celosia::core::arrow(int key) { return !mirrored() ? key : key == keys::left ? keys::right : key == keys::right ? keys::left : key; }
t_vec2 celosia::core::in_window(t_vec2 pos) {
	if (!from_right || pos.x == -FLT_MAX) // that's nowhere
		return pos;
	return t_vec2(shared.turned ? pos.x + width - shared.turned_about : width - pos.x, pos.y);
}
t_rect celosia::core::in_window(const t_rect& rect) { return from_right ? flipped(in_ui(rect), width) : rect; }
t_vec2 celosia::core::from_window(t_vec2 pos) {
	return shared.turned && pos.x != -FLT_MAX ? t_vec2(pos.x - width + shared.turned_about, pos.y) : window_to_ui(pos);
}
t_rect celosia::core::from_window(const t_rect& rect) { return from_right ? in_ui(flipped(rect, width)) : rect; }
t_rect celosia::core::clip_in_window(const t_surface* s) { return from_right ? flipped(clip_in_ui(s), width) : s->clip; }
t_rect celosia::core::window_rect() { return in_ui(t_rect(t_vec2(0.f, 0.f), ui::display_size)); }

celosia::core::from_left::from_left() {
	if (mirrored())
		begin(cursor().x, cursor().x + room().x);
}

celosia::core::from_left::from_left(float left, float right) {
	if (mirrored())
		begin(left, right);
}

void celosia::core::from_left::begin(float left, float right) {
	drawlist = core::drawlist();
	vertices = drawlist->vertices.size();
	constants = (int)effects::constants.size();
	batched = (int)effects::batch.size();
	shared.mirrored = false;
	shared.turned = true;
	shared.turned_about = left + right;
	last.rect = in_ui(last.rect);
}

static void flip(t_drawlist* drawlist, int from, float about) { // the vertices from that one on
	for (int i = from; i < drawlist->vertices.size(); i++)
		drawlist->vertices[i].pos.x = about - drawlist->vertices[i].pos.x;
}

celosia::core::from_left::~from_left() { // it was drawn as it should look, mirrored it comes out of the frame's mirroring like that
	if (!drawlist)
		return;
	flip(drawlist, vertices, shared.turned_about);
	effects::mirror(constants, batched, shared.turned_about);
	last.rect = in_ui(last.rect);
	shared.mirrored = true;
	shared.turned = false;
}

static void mirror() { // the finished frame
	const float scale = data.scale.x;
	for (t_drawlist* list : data.lists) {
		flip(list, 0, width);
		for (t_draw& command : list->draws) // cut off at the same pixels as from the left, which one that's in the middle of a pixel leaves out
			command.clip = t_rect(width - floorf(command.clip.max.x * scale) / scale, command.clip.min.y, width - floorf(command.clip.min.x * scale) / scale, command.clip.max.y);
	}
	celosia::effects::mirror(0, 0, width);
}

static t_surface* surface_under(t_vec2 mouse) { // the deepest surface under the mouse, popups blocking the window
	t_surface* root = nullptr;
	for (int i = (int)roots_last.size() - 1; i >= 0 && !root; i--)
		if (roots_last[i]->floating && roots_last[i]->hover_rect.contains(mouse))
			root = roots_last[i];
	if (root) {}
	else if (!popups.empty()) { // only a popup can be hovered then, clicking anywhere else closes them
		for (int i = (int)popups.size() - 1; i >= 0 && !root; i--) {
			t_surface* popup = celosia::core::find(popups[i].id);
			if (popup && popup->shown && popup->frame == frame_count - 1 && popup->hover_rect.contains(mouse))
				root = popup;
		}
	}
	else {
		for (int i = (int)roots_last.size() - 1; i >= 0 && !root; i--)
			if (roots_last[i]->kind == t_surface::window && roots_last[i]->hover_rect.contains(mouse))
				root = roots_last[i];
	}
	for (t_surface* s = root; s; ) { // into the scroll areas, the last one begun is on top
		t_surface* child = nullptr;
		for (int i = (int)s->children.size() - 1; i >= 0 && !child; i--)
			if (s->children[i]->hover_rect.contains(mouse))
				child = s->children[i];
		if (!child)
			return s;
		s = child;
	}
	return nullptr;
}

static t_id under_wheel(float notches) { // the innermost surface under the mouse that can scroll that way, the window doesn't. when none can the innermost that could the other way
	using namespace celosia;
	constexpr double pause = 0.5; // seconds
	const t_vec2 mouse = input::pointing.on ? window_to_ui(input::pointing.pos) : mouse_in_ui(), moved = mouse - scrolled.mouse;
	const bool by_itself = input::wheel_goes_on(), goes_on = by_itself || (ui::time < scrolled.until && larger(fabsf(moved.x), fabsf(moved.y)) <= 8.f * style::scale);
	const t_surface* const last_one = goes_on ? core::find(scrolled.id) : nullptr;
	t_id target = last_one && last_one->frame == frame_count - 1 && last_one->scroll_max > 0.0 ? last_one->id : 0;
	const t_surface* const first = by_itself ? nullptr : input::pointing.on ? surface_under(mouse) : hovered; // what was pushed takes no other one along once it's gone
	for (const bool any : { false, true })
		for (const t_surface* s = first; s && !target && !(s->to_side && input::key_down(keys::shift)); s = s->parent)
			if (s->kind != t_surface::window && s->scroll_max > 0.0 && (any || (notches > 0.f ? s->scroll_target > 0.0 : s->scroll_target < s->scroll_max)))
				target = s->id;
	if (target)
		scrolled = { target, ui::time + pause, mouse };
	return target;
}

void celosia::core::new_frame() {
	frame_count++;
	if (!trials && !trial && !seen.empty())
		std::vector<t_seen>().swap(seen);
	default_font = style::themes::active.fonts.text.get();
	shared.font = default_font;
	shared.font_size = font_size();
	shared.white = resources::fonts::atlas.white;
	shared.lines = resources::fonts::atlas.lines;
	shared.window = t_rect(t_vec2(0.f, 0.f), ui::display_size);
	shared.mirrored = from_right = ui::right_to_left;
	shared.turned = false;
	width = ui::size.x; // like the display's, but it stays when the window is minimized

	// the held item lets go once it's gone (its popup closed, its tab switched), or for a click on no item, with the button
	if (active_id == void_id ? !input::mouse_down(input::left) : !active_alive)
		active_id = 0;
	active_alive = false;
	hovered_id = text_clicked = 0;

	hovered = window::over_edge(popups.empty()) ? nullptr : surface_under(mouse_in_ui());
	wheel_target = 0;
	if (const float notches = input::wheel(); notches != 0.f)
		wheel_target = under_wheel(notches);

#ifdef CELOSUI_DEBUG
	ids_added.clear();
#endif
	taken.clear();
	if (take_next && typing())
		for (const int key : { keys::up, keys::down, keys::enter, keys::tab, keys::escape })
			while (input::take(key))
				taken.push_back(key);
	take_next = false;
	last = {};
	focusables.clear();
	focus_default = 0;
	pressed_id = 0;
	keys_taken.fill(false);
	edit_cursor_set = false;
	roots.clear();
	if (widgets::drag::begins)
		widgets::drag::begins();
}

static int find_focusable(t_id id) {
	for (int i = 0; i < (int)focusables.size(); i++)
		if (focusables[i].id == id)
			return i;
	return -1;
}

static int step(int from, int level, int direction) { // the next (1) or previous (-1) item in the level, around the end. from -1: the first or last
	const int count = (int)focusables.size();
	for (int k = 1; k <= count; k++) {
		const int i = from < 0 ? (direction > 0 ? k - 1 : count - k) : ((from + direction * k) % count + count) % count;
		if (focusables[i].level == level && !focusables[i].passed_over)
			return i;
	}
	return -1;
}

static float box_gap(float min_a, float max_a, float min_b, float max_b) { // from a to b on one axis, 0 when they overlap on it
	return min_b > max_a ? min_b - max_a : min_a > max_b ? max_b - min_a : 0.f;
}

static int nearest(int from, int arrow) { // the closest item that way, by the gap between them and then between their centers
	const t_focusable& current = focusables[from];
	const t_vec2 center = current.rect.center();
	int best = -1;
	float best_gap = FLT_MAX, best_centers = FLT_MAX;
	for (int i = 0; i < (int)focusables.size(); i++) {
		const t_focusable& f = focusables[i];
		if (i == from || f.level != current.level || f.passed_over)
			continue;
		if (f.surface != current.surface && !f.rect.overlaps(clip_in_ui(f.surface))) // in another surface only what shows, in its own it scrolls into view
			continue;
		// which way it is: along the gap between the boxes, or between the centers when they overlap
		t_vec2 d(box_gap(current.rect.min.x, current.rect.max.x, f.rect.min.x, f.rect.max.x), box_gap(current.rect.min.y, current.rect.max.y, f.rect.min.y, f.rect.max.y));
		const float gap = fabsf(d.x) + fabsf(d.y);
		const t_vec2 c = f.rect.center() - center;
		const float centers = fabsf(c.x) + fabsf(c.y);
		if (d.x == 0.f && d.y == 0.f)
			d = c;
		const int way = fabsf(d.x) > fabsf(d.y) ? (d.x > 0.f ? celosia::keys::right : celosia::keys::left) : (d.y > 0.f ? celosia::keys::down : celosia::keys::up);
		if (way != arrow || (d.x == 0.f && d.y == 0.f))
			continue;
		if (gap < best_gap || (gap == best_gap && centers < best_centers)) {
			best_gap = gap;
			best_centers = centers;
			best = i;
		}
	}
	return best;
}

static void scroll_into_view(t_surface* s, t_rect rect) { // with a little room around it. then what it's in, in what that's in
	const float room = celosia::style::general::spacing.y + 3.f * celosia::style::scale;
	for (; s && s->kind != t_surface::window; s = s->parent) {
		const t_rect& view = s->parent ? s->inner : s->clip;
		const double before = s->scroll_target;
		rect.move(t_vec2(0.f, (float)(s->scroll - before))); // it may still be on its way there
		if (rect.min.y - room < view.min.y)
			s->scroll_target = larger(before + rect.min.y - room - view.min.y, 0.0);
		else if (rect.max.y + room > view.max.y)
			s->scroll_target = smaller(before + rect.max.y + room - view.max.y, larger(s->scroll_max, before)); // a list may have sent it further already, it grew
		if (s->scroll_target != before)
			celosia::ui::animate();
		rect.move(t_vec2(0.f, (float)(before - s->scroll_target)));
	}
}

static bool is_in(const t_surface* s, const t_surface* what) {
	while (s && s != what)
		s = s->parent;
	return s != nullptr;
}

static t_surface* to_page(const t_focusable* current) { // what page down and the like scroll: what the keyboard is in, the mouse is over, or the largest one that does. null when there's none
	t_surface* const popup = popups.empty() ? nullptr : celosia::core::find(popups.back().id);
	if (!popup && !popups.empty()) // it only just opened
		return nullptr;
	const auto scrolls = [&](const t_surface* s) { return s->kind != t_surface::window && s->scroll_max > 0.0 && s->shown && s->frame == frame_count && (!popup || is_in(s, popup)); };
	for (t_surface* s : { current ? current->surface : nullptr, hovered })
		for (; s; s = s->parent)
			if (scrolls(s))
				return s;
	t_surface* largest = nullptr;
	for (const auto& entry : surfaces)
		if (scrolls(entry.second.get()) && (!largest || entry.second->clip.area() > largest->clip.area()))
			largest = entry.second.get();
	return largest ? largest : popup; // in a menu they still go to the first and the last
}

static void page(t_surface* s, const t_focusable* current, int key) { // current: the one the keyboard is on, it goes along when that's in there
	using namespace celosia;
	const float height = s->inner.height();
	const double before = s->scroll_target;
	const bool all = key == keys::home || key == keys::end, down = key == keys::page_down || key == keys::end;
	const double by = all ? s->scroll_max : larger(height - core::font_size() * 2.f, height * 0.5f); // a little of what was there stays
	s->scroll_target = clamp(before + (down ? by : -by), 0.0, s->scroll_max);
	if (all) // not through all of a long list
		s->scroll_eased = down ? larger(s->scroll_eased, s->scroll_max - height) : smaller(s->scroll_eased, (double)height);
	ui::animate();
	if (!current || !is_in(current->surface, s))
		return;
	if (paging != s->id) // otherwise it's still on its way from the last time
		paged_to = current->rect.center() + t_vec2(0.f, (float)(s->scroll - before));
	paging = s->id;
	if (all || s->scroll_target == before) // it goes to the last one, or the first
		paged_to.y = down ? s->clip.max.y : s->clip.min.y;
	paged_to.y = clamp(paged_to.y, s->clip.min.y, s->clip.max.y);
}

static int paged() { // the item that's at paged_to once the surface is there, -1 when that isn't known yet or there's none
	const t_surface* s = celosia::core::find(paging);
	if (!s || s->frame != frame_count) {
		paging = 0;
		return -1;
	}
	int best = -1;
	float best_gap = FLT_MAX;
	for (int i = 0; i < (int)focusables.size(); i++) {
		t_rect rect = focusables[i].rect;
		rect.move(t_vec2(0.f, (float)(s->scroll - s->scroll_target)));
		if (focusables[i].passed_over || !is_in(focusables[i].surface, s) || rect.max.y <= s->clip.min.y || rect.min.y >= s->clip.max.y)
			continue;
		const float gap = fabsf(box_gap(rect.min.x, rect.max.x, paged_to.x, paged_to.x)) + fabsf(box_gap(rect.min.y, rect.max.y, paged_to.y, paged_to.y));
		if (gap < best_gap) {
			best_gap = gap;
			best = i;
		}
	}
	// a long list only has the rows that show, others may turn up on the way
	if (fabs(s->scroll - s->scroll_target) >= 1.0 && (best < 0 || best_gap > focusables[best].rect.height()))
		return -1;
	paging = 0;
	return best;
}

static void navigate() {
	using namespace celosia;
	activate_id = 0;
	int current = focus_id ? find_focusable(focus_id) : -1;
	if (current < 0) // its item is gone
		focus_id = 0;
	else
		focus_level = focusables[current].level;

	const int level = (int)popups.size();
	const auto go_to = [&](int i) {
		focus_id = focusables[i].id;
		focus_level = level;
		focus_visible = true;
		core::edit(focusables[i].text ? focus_id : 0);
		scroll_into_view(focusables[i].surface, focusables[i].rect);
		current = i;
	};
	const int asked = focus_next ? find_focusable(focus_next) : -1;
	focus_next = 0;
	if (asked >= 0 && focusables[asked].level == level) {
		go_to(asked);
		return;
	}

	const bool window_focused = input::focused();
	const bool typing = core::typing();
	if (window_focused && typing && input::key_pressed(keys::escape, false)) { // out of the text box, the ring stays on it
		core::edit(0);
		focus_visible = core::keyboard_nav;
		return;
	}
	if (window_focused && input::key_pressed(keys::escape, false)) { // out of the popup, back to what opened it
		if (!popups.empty())
			core::close_popups((int)popups.size() - 1);
		else
			focus_visible = false;
		return;
	}
	if (!core::keyboard_nav || !window_focused) {
		focus_visible = false;
		return;
	}

	int next = -1;
	if (level > 0 && popups.back().keyboard && focus_level != level) { // a popup opened with the keyboard starts on its default item, or its first
		const int fallback = focus_default && focus_default_level == level ? find_focusable(focus_default) : -1;
		next = fallback >= 0 ? fallback : step(-1, level, 1);
	}
	const bool here = current >= 0 && focusables[current].level == level;
	bool backwards = input::key_down(keys::shift);
	for (const input::t_typed& typed : input::typed()) // as it was when tab went down, shift may be up again by now
		if (typed.key == keys::tab)
			backwards = typed.shift;
	const bool modifier = input::key_down(keys::control) || input::key_down(keys::alt);
	if (next < 0 && input::key_pressed(keys::tab) && !modifier) // the first press only shows where it is
		next = here && !focus_visible && !typing ? current : step(here ? current : -1, level, backwards ? -1 : 1);
	for (int arrow = keys::left; next < 0 && !typing && arrow <= keys::down; arrow++)
		if (input::key_pressed(arrow) && !keys_taken[arrow]) {
			const int found = here && focus_visible ? nearest(current, core::arrow(arrow)) : -1;
			next = !here ? step(-1, level, 1) : found >= 0 ? found : current;
		}
	for (int key = keys::page_up; next < 0 && !typing && !modifier && key <= keys::home; key++)
		if (input::key_pressed(key) && !keys_taken[key]) {
			const t_focusable* const at = here ? &focusables[current] : nullptr;
			if (t_surface* s = to_page(at))
				page(s, focus_visible ? at : nullptr, key);
		}
	if (next >= 0 || !focus_visible || !here)
		paging = 0;
	else if (paging)
		next = paged();
	if (next >= 0)
		go_to(next);

	const auto pressed = [](int key) { return input::key_pressed(key, false) && !keys_taken[key]; };
	if (focus_visible && !core::typing() && current >= 0 && focusables[current].level == level && (pressed(keys::enter) || pressed(keys::space))) {
		activate_id = focus_id;
		scroll_into_view(focusables[current].surface, focusables[current].rect); // it may have been scrolled away
	}
}

static t_rect ring;
static float ring_alpha = 0.f;

static void draw_ring() { // around the item the keyboard is on, sliding from the last one, fading in and out
	using namespace celosia;
	const int i = focus_id ? find_focusable(focus_id) : -1;
	const bool show = core::keyboard_nav && focus_visible && i >= 0 && !core::typing(); // a text box shows it by itself
	const style::scoped who(core::costs::because, "the ring around what the keyboard is on");
	ring_alpha = animations::functions::calc_smooth(ring_alpha, show ? 1.f : 0.f, style::themes::active.color_speed);
	if (i < 0 || ring_alpha < 0.01f || !focusables[i].surface->shown)
		return;

	const t_focusable& f = focusables[i];
	const style::t_look::t_ring& look = style::themes::active.focus;
	const float margin = look.gap * style::scale, thickness = look.thickness * style::scale;
	t_rect goal = f.rect;
	goal.expand(margin);
	if (ring_alpha < 0.05f) // coming in, it starts where it goes
		ring = goal;
	const float speed = look.speed;
	ring = t_rect(animations::functions::calc_smooth(ring.min.x, goal.min.x, speed), animations::functions::calc_smooth(ring.min.y, goal.min.y, speed),
		animations::functions::calc_smooth(ring.max.x, goal.max.x, speed), animations::functions::calc_smooth(ring.max.y, goal.max.y, speed));

	t_drawlist* drawlist = &f.surface->drawlist; // over everything in its surface, a little past its edges
	t_rect clip = clip_in_ui(f.surface);
	clip.expand(margin + thickness);
	t_vec4 color = look.color.get();
	color.w *= ring_alpha;
	drawlist->push_clip(clip.min, clip.max);
	drawlist->rect(ring.min, ring.max, t_color(color), (float)style::general::rounding + margin, thickness);
	drawlist->pop_clip();
}

static void add_to_draw_data(t_surface* s) {
	data.add(&s->drawlist);
	for (t_surface* child : s->children)
		add_to_draw_data(child);
}

void celosia::core::end_frame() {
	widgets::draw_over();
	if (widgets::drag::ends && !trial)
		widgets::drag::ends();
	if (over && !trial) {
		begin_surface(hash("##over"), t_surface::popup, t_vec2(), ui::display_size, t_vec2())->shown = true;
		over();
		end_surface();
	}
	// a click on no item holds nothing, so what the mouse passes over until it's let go doesn't light up (dragging the titlebar)
	if (input::mouse_clicked(input::left) && active_id == 0 && hovered_id == 0)
		active_id = void_id;
	if (input::mouse_clicked(input::left) && active_id == void_id)
		edit(0);

	if (input::mouse_clicked(input::left) || input::mouse_clicked(input::right)) // the mouse took over, the ring goes
		focus_visible = false;

	// a click away from the popups closes them, the ones under the one it landed in stay
	if (!popups.empty() && (input::mouse_clicked(input::left) || input::mouse_clicked(input::right))) {
		t_surface* root = hovered;
		while (root && root->parent)
			root = root->parent;
		int keep = 0;
		for (int i = 0; i < (int)popups.size(); i++)
			if ((root && (popups[i].id == root->id || root->floating)) || popups[i].modal || popups[i].open_frame == frame_count) // a right click may just have opened it
				keep = i + 1;
		close_popups(keep);
	}
	for (int i = 0; i < (int)popups.size(); i++) // what opened a popup that wasn't drawn is gone
		if (popups[i].begin_frame != frame_count && popups[i].open_frame != frame_count) {
			close_popups(i);
			break;
		}
	navigate();
	focus_from = focus_id ? find_focusable(focus_id) : -1;
	if (edit_id && edit_id != focus_id) // the keyboard went elsewhere, or it's gone
		edit(0);
	const std::array<size_t, 3> place = { focus_id, edit_id, popups.size() };
	const bool stayed = place == last_place;
	last_place = place;
	if (!trial) {
		input::settle(stayed && !activate_id && (!pressed_id || pressed_id == edit_id)); // what a press does may only show in the next one
		if (input::settled()) // the keys that waited for it go on
			platform::set_text_input(edit_cursor_set && input::focused() ? &edit_cursor : nullptr);
		draw_ring();
	}
	accessibility::end_frame(stayed);

	data.clear();
	data.size = ui::display_size;
	data.scale = ui::framebuffer_scale;
	for (t_surface* root : roots)
		if (root->shown)
			add_to_draw_data(root);
	if (from_right)
		mirror();
	roots_last = roots;

	for (auto& entry : surfaces) { // what hasn't been drawn for a while keeps its scroll, its draw list lets go of its memory
		t_surface* s = entry.second.get();
		if (s->frame < frame_count && s->drawlist.vertices.has_memory() && ui::time - s->last_used > animations::forget_after)
			s->drawlist.free();
	}
	if (costs::counting)
		costs::built();
}

// a frame that nobody sees leaves everything as it was: where things are and are scrolled to, what's open, where the keyboard is,
// how far what eases got and what's drawn. it has the number of the one that comes next
static auto all_but_surfaces() {
	return std::tie(frame_count, data, roots, roots_last, values, active_id, active_alive, active_frame, active_flags, hovered_id, text_clicked, hovered, wheel_target, scrolled, popups, focusables, focus_id, focus_from, focus_level, focus_visible, focus_default,
		focus_default_level, focus_next, activate_id, pressed_id, pressed_by_key, edit_id, edit_cursor, edit_cursor_set, last_place, take_next, taken, keys_taken, paging, paged_to, celosia::animations::values);
}
template<class... T> static std::tuple<T...> copy(const std::tuple<T&...>& of) { return of; }
static decltype(copy(all_but_surfaces())) before_trial;

namespace celosia::core { void begin_trial(); void end_trial(); }

void celosia::core::begin_trial() {
	trial = true;
	seen.resize(surfaces.size());
	auto it = seen.begin();
	for (const auto& [id, s] : surfaces) {
		it->surface = s.get();
		it->place = *s;
		std::swap(it->drawlist, s->drawlist);
		++it;
	}
	before_trial = copy(all_but_surfaces());
}

void celosia::core::end_trial() {
	trial = false;
	if (surfaces.size() != seen.size()) // the ones that weren't there before
		std::erase_if(surfaces, [](const auto& entry) { return std::none_of(seen.begin(), seen.end(), [&entry](const t_seen& before) { return before.surface == entry.second.get(); }); });
	for (t_seen& before : seen) {
		static_cast<t_surface_place&>(*before.surface) = before.place;
		std::swap(before.drawlist, before.surface->drawlist);
	}
	all_but_surfaces() = std::move(before_trial);
}

t_draw_data* celosia::core::draw_data() { return &data; }
int celosia::core::frame() { return frame_count; }

static t_id seed() { return stack.empty() ? 0 : stack.back()->id_stack.back(); }
t_id celosia::core::id(const char* label) {
	const t_id id = hash(label, seed());
#ifdef CELOSUI_DEBUG
	if (!id_labels.contains(id))
		id_labels[id] = label;
#endif
	return id;
}
t_id celosia::core::id(int n) { return hash_of(n, seed()); }
void celosia::core::push_id(const char* label) { stack.back()->id_stack.push_back(id(label)); }
void celosia::core::push_id(int n) { stack.back()->id_stack.push_back(id(n)); }
void celosia::core::pop_id() { stack.back()->id_stack.pop_back(); }

void celosia::core::repeated_id([[maybe_unused]] t_id id) {
#ifdef CELOSUI_DEBUG
	if (!ids_logged.insert(id).second)
		return;
	const auto label = id_labels.find(id);
	debug::log("two items share the id of \"" + (label != id_labels.end() ? label->second : std::to_string(id)) + "\", give one of them another label (\"label##2\" shows the same text) or push_id() around it");
#endif
}

int celosia::core::repeated_ids() {
#ifdef CELOSUI_DEBUG
	return (int)ids_logged.size();
#else
	return 0;
#endif
}

t_typeface* celosia::core::font() { return default_font ? default_font : style::themes::active.fonts.text.get(); }
float celosia::core::font_size() { return larger(1.f, font()->size); }
float celosia::core::frame_height() { return font_size() + style::frame::size_padding.y * 2.f; }

t_surface* celosia::core::surface() { return stack.empty() ? nullptr : stack.back(); }

t_surface* celosia::core::find(t_id id) {
	const auto it = surfaces.find(id);
	return it != surfaces.end() ? it->second.get() : nullptr;
}

t_drawlist* celosia::core::drawlist() { return &stack.back()->drawlist; }
t_vec2 celosia::core::cursor() { return stack.back()->cursor; }

void celosia::core::set_cursor(t_vec2 local) { set_cursor(local.x, local.y); }
void celosia::core::set_cursor(float x, double y) {
	t_surface* s = stack.back();
	s->cursor = t_vec2(s->pos.x + x, (float)(s->pos.y - s->scroll + y));
}

double celosia::core::content_top(const t_surface* s) {
	return s->scroll < 4000000.0 ? s->cursor_start.y : s->pos.y + s->padding.y - s->scroll; // up to there a float can say it
}

void celosia::core::same_line(float spacing) {
	t_surface* s = stack.back();
	s->cursor = t_vec2(s->cursor_line_end.x + (spacing < 0.f ? style::general::spacing.x : spacing), s->cursor_line_end.y);
	s->line_height = s->line_height_last;
	s->line_text_offset = s->line_text_offset_last;
	s->same_line = true;
}

static t_vec2 region_max(const t_surface* s) { // the bottom right of where content goes, scrolled along with it
	if (s->in_cell)
		return s->cell.max;
	return t_vec2(s->pos.x + s->size.x - s->padding.x - (s->scrollbar ? celosia::style::scrollbar::width : 0.f), (float)(s->pos.y - s->scroll + s->size.y - s->padding.y));
}

t_vec2 celosia::core::available() { return region_max(stack.back()) - stack.back()->cursor; }
t_vec2 celosia::core::room() {
	const t_surface* s = stack.back();
	const float margin = s->in_cell ? 0.f : larger(s->margin - (s->scrollbar ? style::scrollbar::width : 0.f), 0.f);
	return larger(available() - t_vec2(margin, 0.f), t_vec2(0.f, 0.f));
}
float celosia::core::item_width() { return item_width(0.f); }
float celosia::core::item_width(float label) {
	const t_surface* s = stack.back();
	if (s->in_cell && s->cell_fills)
		return whole(larger(s->cell.width() - (label > 0.f ? style::general::inner_spacing.x + label : 0.f), 4.f));
	return whole(s->item_width);
}
float celosia::core::fill_width(float width) {
	const t_surface* s = stack.back();
	return s->in_cell && s->cell_fills ? larger(s->cell.width(), 4.f) : width;
}
float celosia::core::line_end() { return stack.back()->work.max.x; }
float celosia::core::text_offset() { return stack.back()->line_text_offset; }

t_vec2 celosia::core::item_size(t_vec2 size, float default_w, float default_h) {
	const t_surface* s = stack.back();
	const t_vec2 max = region_max(s);
	size.x = size.x == 0.f ? default_w : size.x < 0.f ? larger(4.f, max.x - s->cursor.x + size.x) : size.x;
	size.y = size.y == 0.f ? default_h : size.y < 0.f ? larger(4.f, max.y - s->cursor.y + size.y) : size.y;
	return size;
}

void celosia::core::layout(const t_vec2& size, float text_baseline) {
	t_surface* s = stack.back();
	const float spacing = style::general::spacing.y;
	// an item whose text sits higher than the line's so far grows down by the difference, the text lines up
	const float baseline_offset = text_baseline >= 0.f ? larger(0.f, s->line_text_offset - text_baseline) : 0.f;
	const float line_top = s->same_line ? s->cursor_line_end.y : s->cursor.y;
	const float line_height = larger(s->line_height, s->cursor.y - line_top + size.y + baseline_offset);

	s->cursor_line_end = t_vec2(s->cursor.x + size.x, line_top);
	s->cursor = t_vec2(whole(s->in_cell ? s->cell.min.x : s->pos.x + s->padding.x), whole(line_top + line_height + spacing)); // the next line, on whole pixels
	s->cursor_max = t_vec2(larger(s->cursor_max.x, s->cursor_line_end.x), larger(s->cursor_max.y, s->cursor.y - spacing));
	s->line_height_last = line_height;
	s->line_height = 0.f;
	s->line_text_offset_last = larger(s->line_text_offset, text_baseline);
	s->line_text_offset = 0.f;
	s->same_line = false;
}

void celosia::core::layout(const t_rect& bb, float text_baseline) { layout(bb.size(), text_baseline); }

// one surface for each measure() inside another, and for the scroll areas begun in one
static std::vector<std::unique_ptr<t_surface>> scratch;
static int scratch_used = 0, measures = 0;
static std::vector<celosia::core::t_last> last_before; // of each measure

static t_surface* push_scratch() {
	if (scratch_used == (int)scratch.size())
		scratch.push_back(std::make_unique<t_surface>());
	t_surface* s = scratch[scratch_used++].get();
	s->drawlist.begin(celosia::resources::fonts::atlas.texture); // for what draws without asking whether it shows
	s->drawlist.push_clip(t_vec2(0.f, 0.f), t_vec2(0.f, 0.f));
	s->clip = s->hover_rect = t_rect();
	s->children.clear();
	s->shown = false;
	s->from_left = shared.turned;
	s->about = shared.turned_about;
	stack.push_back(s);
	return s;
}

void celosia::core::begin_measure() {
	const t_surface* from = stack.back();
	t_surface* s = push_scratch();
	measures++;
	last_before.push_back(last);
	s->kind = from->kind;
	s->id = from->id;
	s->id_stack.assign(1, from->id_stack.back());
	s->pos = from->pos, s->size = from->size, s->padding = from->padding;
	s->inner = from->inner, s->work = from->work, s->content_width = from->content_width, s->content_height = from->content_height;
	s->scroll = from->scroll, s->scroll_max = from->scroll_max, s->scrollbar = from->scrollbar;
	s->item_width = from->item_width;
	s->margin = from->margin;
	s->in_cell = from->in_cell, s->cell_fills = from->cell_fills, s->cell = from->cell;
	s->from_left = from->from_left, s->about = from->about;
	s->cursor = s->cursor_start = s->cursor_max = s->cursor_line_end = from->cursor;
	s->line_height = s->line_height_last = s->line_text_offset = s->line_text_offset_last = 0.f;
	s->same_line = false;
}

t_vec2 celosia::core::end_measure() {
	const t_surface* s = stack.back();
	const t_vec2 size = s->cursor_max - s->cursor_start;
	stack.pop_back();
	scratch_used--;
	measures--;
	last = last_before.back();
	last_before.pop_back();
	return size;
}

bool celosia::core::measuring() { return measures > 0; }

celosia::core::t_cell_before celosia::core::begin_cell(const t_rect& cell, bool fills) {
	t_surface* s = stack.back();
	const t_cell_before before = { s->cursor, s->cursor_max, s->cursor_line_end, s->line_height, s->line_height_last, s->line_text_offset, s->line_text_offset_last, s->same_line, s->in_cell, s->cell_fills, s->cell, s->work };
	s->in_cell = true;
	s->cell_fills = fills;
	s->cell = cell;
	s->work.min.x = cell.min.x;
	s->work.max.x = cell.max.x;
	s->cursor = s->cursor_max = s->cursor_line_end = cell.min;
	s->line_height = s->line_height_last = s->line_text_offset = s->line_text_offset_last = 0.f;
	s->same_line = false;
	return before;
}

t_vec2 celosia::core::end_cell(const t_cell_before& before) {
	t_surface* s = stack.back();
	const t_vec2 size = s->cursor_max - s->cell.min;
	s->cursor = before.cursor, s->cursor_max = before.cursor_max, s->cursor_line_end = before.cursor_line_end;
	s->line_height = before.line_height, s->line_height_last = before.line_height_last;
	s->line_text_offset = before.line_text_offset, s->line_text_offset_last = before.line_text_offset_last;
	s->same_line = before.same_line, s->in_cell = before.in_cell, s->cell_fills = before.cell_fills;
	s->cell = before.cell, s->work = before.work;
	return size;
}

bool celosia::core::add(const t_rect& bb, t_id id, int flags) {
	if (measuring())
		return false;
	const bool takes_focus = id != 0 && !disabled && !(flags & item_no_focus);
	last = { id, bb, stack.back(), takes_focus };
	last.vertices = stack.back()->drawlist.vertices.size();
	last.indices = stack.back()->drawlist.indices.size();
	last.areas = (int)stack.back()->children.size();
#ifdef CELOSUI_DEBUG
	if (id != 0 && !ids_added.insert(id).second)
		repeated_id(id);
#endif
	if (id != 0 && id == active_id)
		active_alive = true;
	if (takes_focus) // clipped ones too, the keyboard scrolls to them
		focusables.push_back({ id, in_ui(bb), stack.back(), popup_depth, (flags & item_text) != 0, passed_over });
	if (trial) { // it may be out of view only because of what's being tried
		accessibility::drawing();
		return true;
	}
	// clipped away it's left out, unless it's held: a slider dragged out of view keeps following the mouse. or pressed with enter
	return shows_in(bb, stack.back()) || (id != 0 && (id == active_id || id == activate_id || id == reached));
}

bool celosia::core::hoverable(const t_rect& bb, t_id id) {
	if (measuring())
		return false;
	t_surface* s = stack.back();
	if (s != hovered)
		return false;
	t_rect visible = in_ui(bb);
	visible.clip(clip_in_ui(s));
	if (!visible.contains(mouse_in_ui()))
		return false;
	if ((hovered_id != 0 && hovered_id != id) || (active_id != 0 && active_id != id))
		return false;
	if (id != 0)
		hovered_id = id;
	return true;
}

void celosia::core::scroll_at_edge() {
	const float room = 2.f * font_size(), speed = 30.f * font_size() * animations::delta_time; // right at the edge, or past it
	const t_vec2 mouse = mouse_in_ui(), inside = clamp(mouse, t_vec2(1.f, 1.f), ui::display_size - t_vec2(1.f, 1.f));
	for (t_surface* s = mouse.x != -FLT_MAX ? surface_under(inside) : nullptr; s; s = s->parent) {
		const float edge = smaller(room, s->hover_rect.height() * 0.25f), above = s->hover_rect.min.y + edge - mouse.y, below = mouse.y - s->hover_rect.max.y + edge;
		const float out = above > 0.f ? -above : larger(below, 0.f);
		const double to = clamp(s->scroll_target + clamp(out / larger(edge, 1.f), -1.f, 1.f) * speed, 0.0, s->scroll_max);
		if (s->kind == t_surface::window || out == 0.f || to == s->scroll_target)
			continue;
		s->scroll_target = to;
		ui::animate();
		return;
	}
}

float celosia::core::wheel_to_side(const t_rect& bb, t_id id) {
	const float notches = input::wheel_to_side();
	if (notches == 0.f || measuring())
		return 0.f;
	const bool on_it = (hovered && hovered->id == id && active_id == 0) || (hoverable(bb, 0) && input::wheel() == 0.f); // next to it the ones up and down are what's around it's
	if (input::wheel_goes_on() ? scrolled_to_side != id : !on_it) // what was pushed goes on wherever the mouse is
		return 0.f;
	scrolled_to_side = id;
	return notches;
}

bool celosia::core::over_last(bool whatever_is_held) {
	if (measuring() || !last.surface || (last.surface != hovered && (!last.on_it || last.on_it != hovered)))
		return false;
	t_rect visible = in_ui(last.rect);
	visible.clip(clip_in_ui(last.surface));
	return visible.contains(mouse_in_ui()) && (whatever_is_held || active_id == 0 || (last.id != 0 && active_id == last.id));
}

bool celosia::core::asks_for_menu() { return input::mouse_clicked(input::right) && (text_clicked == 0 || text_clicked == last.id) && over_last(); }

bool celosia::core::button(const t_rect& bb, t_id id, bool* out_hovered, bool* out_held, int flags) {
	if (disabled || measuring()) {
		if (active_id == id && !measuring()) // it was disabled while held
			active_id = 0;
		if (out_hovered) *out_hovered = false;
		if (out_held) *out_held = false;
		return false;
	}
	const bool is_hovered = hoverable(bb, id);
	if (is_hovered && input::mouse_clicked(input::left)) {
		active_id = id;
		active_alive = true;
		active_frame = frame_count;
		active_flags = flags;
		if (!(flags & item_no_focus)) { // the keyboard carries on from here
			focus_id = id;
			focus_level = popup_depth;
			edit(flags & item_text ? id : 0);
		}
	}
	if (is_hovered && input::mouse_clicked(input::right) && (flags & item_text)) { // its menu is about where it was clicked
		text_clicked = focus_id = id;
		focus_level = popup_depth;
		edit(id);
	}
	bool is_held = false, pressed = false;
	if (active_id == id) {
		if (input::mouse_down(input::left))
			is_held = true;
		else { // let go, a press when it's over the item
			pressed = is_hovered;
			active_id = 0;
		}
	}
	if (id == activate_id)
		pressed = true;
	if (id == activate_id && (flags & item_text))
		edit(id);
	if (pressed) {
		pressed_id = id;
		pressed_by_key = id == activate_id;
	}
	if (out_hovered) *out_hovered = is_hovered;
	if (out_held) *out_held = is_held;
	return pressed;
}

bool celosia::core::focused(t_id id) { return keyboard_nav && focus_visible && focus_id == id && !disabled && !measuring(); }

bool celosia::core::has_keyboard(t_id id) { return keyboard_nav && id != 0 && focus_id == id && focus_level == (int)popups.size() && !disabled && !measuring(); }

bool celosia::core::focus_key(t_id id, int key, bool ring) {
	key = arrow(key);
	if (!(ring ? focused(id) : has_keyboard(id)) || !input::focused() || !input::key_pressed(key))
		return false;
	keys_taken[key & 0xFF] = true;
	return true;
}

bool celosia::core::step_value(t_id id, float* v, float from, float to, float step, bool upright) {
	const float ten = step * 10.f, by = input::key_down(keys::shift) ? ten : step;
	float value = *v;
	if (focus_key(id, upright ? keys::up : keys::right))
		value += by;
	if (focus_key(id, upright ? keys::down : keys::left))
		value -= by;
	if (focus_key(id, keys::page_up))
		value += ten;
	if (focus_key(id, keys::page_down))
		value -= ten;
	if (focus_key(id, keys::home))
		value = from;
	if (focus_key(id, keys::end))
		value = to;
	if (value != *v) // one outside of the range stays as it is until it's moved
		value = clamp(value, smaller(from, to), larger(from, to));
	return std::exchange(*v, value) != value;
}

void celosia::core::edit(t_id id) {
	if (id == edit_id)
		return;
	input::end_composition(); // what it was putting together was for the last one
	edit_id = id;
	if (id && id != focus_id) {
		focus_id = id;
		focus_level = popup_depth;
	}
}

bool celosia::core::editing(t_id id) { return id != 0 && edited() == id && !disabled && !measuring(); }
t_id celosia::core::edited() { return edit_id == focus_id && focus_level == (int)popups.size() ? edit_id : 0; }
bool celosia::core::typing() { return edited() != 0; }

void celosia::core::take_keys() { take_next = true; }
const std::vector<int>& celosia::core::taken_keys() { return taken; }

void celosia::core::text_cursor(const t_rect& rect) {
	edit_cursor = in_window(rect);
	edit_cursor_set = true;
}

void celosia::core::press(t_id id) { activate_id = id; }
void celosia::core::focus(t_id id) { focus_next = id; }
void celosia::core::show(t_id surface, const t_rect& rect) {
	if (t_surface* s = find(surface)) {
		scroll_into_view(s, rect);
		s->sent = true;
	}
}
t_id celosia::core::keyboard_item() { return focus_level == (int)popups.size() && find_focusable(focus_id) >= 0 ? focus_id : 0; }
bool celosia::core::keyboard_shows() { return keyboard_nav && focus_visible && focus_id != 0 && focus_level == (int)popups.size(); }

bool celosia::core::key_taken(int key) { return keys_taken[arrow(key) & 0xFF]; }

int celosia::core::item_count() { return (int)focusables.size(); }
t_id celosia::core::item_at(int index) { return focusables[index].id; }
int celosia::core::keyboard_from() { return focus_from; }
bool celosia::core::keyboard_goes(t_id surface, float* y) {
	const t_surface* s = paging == surface ? find(paging) : nullptr;
	if (s)
		*y = (float)(paged_to.y + s->scroll_target - s->scroll);
	return s != nullptr;
}

bool celosia::core::keyboard_in(int from) {
	for (int i = from; focus_id != 0 && i < (int)focusables.size(); i++)
		if (focusables[i].id == focus_id)
			return true;
	return false;
}

void celosia::core::default_focus(t_id id) {
	if (measuring())
		return;
	focus_default = id;
	focus_default_level = popup_depth;
}

t_id celosia::core::active() { return active_id == void_id ? 0 : active_id; }
bool celosia::core::activated(t_id id) { return active_id == id && active_frame == frame_count; }
bool celosia::core::only_pressed() { return active() == 0 || !(active_flags & (item_text | item_moves)); }
void celosia::core::keeps_mouse() { active_flags |= item_moves; }
void celosia::core::let_go() { active_id = void_id; }
void celosia::core::keep_bytes(t_id id, uint64_t bytes) { values[id] = bytes; }

bool celosia::core::kept_bytes(t_id id, uint64_t* bytes) {
	const auto it = values.find(id);
	if (it != values.end())
		*bytes = it->second;
	return it != values.end();
}
void celosia::core::hover(t_id id) { hovered_id = id; }

t_surface* celosia::core::begin_surface(t_id id, t_surface::e_kind kind, t_vec2 pos, t_vec2 size, t_vec2 padding, double content) {
	if (measuring()) { // what's in a scroll area doesn't change how much room it takes
		t_surface* s = push_scratch();
		s->kind = kind;
		s->id = id;
		s->id_stack.assign(1, id);
		s->pos = whole(pos), s->size = size, s->padding = padding;
		s->before = last;
		s->scroll = s->scroll_max = 0.0, s->scrollbar = false, s->content_width = 0.f, s->content_height = 0.0;
		s->inner = t_rect(s->pos, s->pos + size);
		s->work = t_rect(s->pos + padding, s->pos + size - padding);
		s->item_width = whole(size.x * 0.65f);
		s->in_cell = false;
		s->margin = 0.f;
		s->cursor = s->cursor_start = s->cursor_max = s->cursor_line_end = s->work.min;
		s->line_height = s->line_height_last = s->line_text_offset = s->line_text_offset_last = 0.f;
		s->same_line = false;
		return s;
	}
	std::unique_ptr<t_surface>& slot = surfaces[id];
	if (!slot)
		slot = std::make_unique<t_surface>();
	t_surface* s = slot.get();
	const bool created = s->frame == -1;
	const bool appearing = s->frame < frame_count - 1; // wasn't there last frame

	s->kind = kind;
	s->floating = s->sent = false;
	s->before = last;
	s->id = id;
	s->parent = kind == t_surface::scroll_area ? surface() : nullptr;
	(s->parent ? s->parent->children : roots).push_back(s);
	s->children.clear();
	s->id_stack.assign(1, id);
	s->frame = frame_count;
	s->last_used = ui::time;
	s->shown = !(kind == t_surface::popup && appearing) && (!s->parent || s->parent->shown);
	s->pos = whole(pos);
	s->size = size;
	s->padding = padding;
	s->from_left = shared.turned;
	s->about = shared.turned_about;
	s->item_width = kind == t_surface::popup ? whole(font_size() * 16.f) : whole(size.x * 0.65f);

	if (s->scale != style::scale) { // it's on another monitor now, and still scrolled to the same place
		const float larger = created ? 1.f : style::scale / s->scale;
		s->content_width *= larger, s->content_height *= larger;
		s->scroll *= larger, s->scroll_target *= larger, s->scroll_eased *= larger;
		s->scale = style::scale;
	}

	// a scrollbar when last frame's content didn't fit
	s->content_known = content >= 0.0;
	if (s->content_known)
		s->content_height = content;
	s->scrollbar = kind != t_surface::window && (!created || s->content_known) && s->content_height + padding.y * 2.f > size.y;
	s->inner = t_rect(s->pos, s->pos + size - t_vec2(s->scrollbar ? style::scrollbar::width : 0.f, 0.f));
	s->scroll_max = larger(0.0, s->content_height + padding.y * 2.f - s->inner.height());
	s->scroll = smaller(s->scroll, s->scroll_max);

	// what's around it clips it: the viewport, a scroll area also what it's in. the hover rect is the part that shows
	const t_rect host = s->parent ? in_ui(clip_in_ui(s->parent)) : window_rect();
	s->hover_rect = t_rect(s->pos, s->pos + size);
	s->hover_rect.clip(host);
	s->hover_rect = in_ui(s->hover_rect);

	t_drawlist& dl = s->drawlist;
	dl.begin(resources::fonts::atlas.texture);
	const float further = trial ? 2000.f : 0.f; // what's out of view may only be that because of what's being tried, it's drawn too
	dl.push_clip(host.min - t_vec2(further, further), host.max + t_vec2(further, further), false);
	stack.push_back(s);
	if (trial)
		accessibility::drawing();
	if (kind == t_surface::window)
		dl.fill_rect(s->pos, s->pos + size, style::window::background_color(), style::window::rounding());
	s->clip = host; // the scrollbar is outside of where the content goes
	if (wheel_target == id)
		scroll_by(s, input::wheel());
	if (kind != t_surface::window) {
		if (s->scrollbar) {
			scrollbar(s);
			last = s->before; // not the scrollbar, the text area it's in is told about yet
		}
		// eased towards where the wheel or the scrollbar sent it, on whole pixels
		s->scroll_target = clamp(s->scroll_target, 0.0, s->scroll_max);
		const style::scoped who(costs::because, "scrolling");
		const float left = (float)(s->scroll_target - smaller(s->scroll_eased, s->scroll_max)); // of the way
		s->scroll_eased = s->scrollbar ? s->scroll_target - animations::functions::calc_smooth(left, 0.f, style::general::scroll_speed) : s->scroll_target;
		s->scroll = smaller(std::floor(larger(s->scroll_eased, 0.0) + 0.5), s->scroll_max);
	}

	// items are clipped half the padding in from the sides
	const float inset = whole(padding.x * 0.5f);
	s->clip = t_rect(whole(t_vec2(0.5f + s->inner.min.x + inset, 0.5f + s->inner.min.y)), whole(t_vec2(0.5f + s->inner.max.x - inset, 0.5f + s->inner.max.y)));
	s->clip.clip_inside(host);
	dl.push_clip(s->clip.min - t_vec2(further, further), s->clip.max + t_vec2(further, further), true);

	s->work.min = whole(s->inner.min - t_vec2(0.f, (float)s->scroll) + padding);
	s->work.max = s->work.min + t_vec2(larger(0.f, size.x - padding.x * 2.f - (s->scrollbar ? style::scrollbar::width : 0.f)), larger((float)s->content_height, size.y - padding.y * 2.f));
	s->cursor_start = s->pos + padding - t_vec2(0.f, (float)s->scroll);
	s->cursor = s->cursor_line_end = s->cursor_max = s->cursor_start;
	s->line_height = s->line_height_last = s->line_text_offset = s->line_text_offset_last = 0.f;
	s->same_line = false;
	s->in_cell = false;
	s->margin = 0.f;
	return s;
}

void celosia::core::end_surface() {
	t_surface* s = stack.back();
	if (measuring()) {
		stack.pop_back();
		scratch_used--;
		last = s->before;
		return;
	}
	float width = whole(s->cursor_max.x - s->cursor_start.x);
	double height = s->content_known ? s->content_height : std::trunc(s->cursor_max.y - content_top(s));
	if (std::isnan(width + height)) // of an item with a size that isn't a number, it would stay scrolled to nowhere
		width = 0.f, height = 0.0;
	if (width != s->content_width || height != s->content_height || (s->scrollbar && s->scroll_target != s->scroll_eased)) // neither shows before the next frame
		ui::animate();
	s->content_width = width;
	s->content_height = height;
	if (trial)
		accessibility::drawing();
	if (s->scrollbar)
		next_to_scrollbar(s);
	s->drawlist.pop_clip();
	if (s->kind == t_surface::popup)
		popup::border(s);
	if (s->from_left) // its effects are with the ones of what it's in
		flip(&s->drawlist, 0, s->about);
	stack.pop_back();
	last = s->before;
}

void celosia::core::open_popup(t_id id, bool keyboard, bool modal) {
	if (measuring())
		return;
	if ((int)popups.size() > popup_depth && popups[popup_depth].id == id)
		return; // already open
	popups.resize(popup_depth); // a popup opened at a level replaces the ones that were open there and over it
	scrolled = {}; // what's under it stays where it is
	if (!trial)
		input::stop_wheel();
	const t_id opener = pressed_id ? pressed_id : focus_id;
	popups.push_back({ id, frame_count, -1, opener, keyboard || (pressed_id && pressed_by_key), modal, edit_id != 0 && edit_id == opener });
}

bool celosia::core::popup_open(t_id id) { return !measuring() && (int)popups.size() > popup_depth && popups[popup_depth].id == id; }
void celosia::core::close_popups(int level) {
	level = larger(level, 0);
	if (level >= (int)popups.size())
		return;
	const t_popup closes = popups[level];
	if (focus_level > level) { // the keyboard was in what closes, it goes back to what opened it
		focus_id = closes.opener;
		focus_level = level;
	}
	popups.resize(level);
	if (closes.typing && closes.opener == focus_id)
		edit(focus_id);
}
void celosia::core::close_popup() { close_popups(popup_depth - 1); }
int celosia::core::modal_level() {
	for (int i = (int)popups.size(); i > 0; i--)
		if (popups[i - 1].modal)
			return i;
	return 0;
}
int celosia::core::popup_count() { return (int)popups.size(); }
bool celosia::core::pressed_by_keyboard() { return pressed_id != 0 && pressed_by_key; }
int celosia::core::popup_level() { return popup_depth; }
t_id celosia::core::popup_opener() { return (int)popups.size() > popup_depth ? popups[popup_depth].opener : 0; }

void celosia::core::begin_popup() {
	popups[popup_depth].begin_frame = frame_count;
	popup_depth++;
}

void celosia::core::end_popup() { popup_depth--; }

static const celosia::ui::t_kept surfaces_kept(data, surfaces, stack, roots, roots_last, frame_count, default_font, values, from_right, width, active_id, active_alive, active_frame, active_flags, hovered_id, text_clicked, hovered, wheel_target, scrolled, scrolled_to_side, popups, popup_depth, scratch, scratch_used, measures, last_before, celosia::core::over, celosia::core::trials);
static const celosia::ui::t_kept keyboard_kept(focusables, focus_id, focus_from, focus_level, focus_visible, focus_default, focus_default_level, focus_next, activate_id, pressed_id, pressed_by_key, edit_id, edit_cursor, edit_cursor_set, last_place, take_next, taken, keys_taken, paging, paged_to, ring, ring_alpha);
