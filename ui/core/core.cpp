#include "../ui.h"
#include <unordered_set>
#include <utility>

// the state behind core.h. the layout follows the rules ImGui's had (where a line ends, how text on a line lines up,
// what gets rounded to whole pixels) so items land where they did

using celosia::core::t_surface;

static ImDrawListSharedData shared; // what every draw list needs from the font atlas
static ImDrawData data;
static std::unordered_map<ImGuiID, std::unique_ptr<t_surface>> surfaces;
static std::vector<t_surface*> stack;              // surfaces being filled, the current one last
static std::vector<t_surface*> roots, roots_last;  // windows and popups in the order they were begun, this frame and last
static int frame_count = 0;
static ImFont* default_font = nullptr;
static ImGuiStorage storage_values;

// a ui from the right, see core.h. shared.Turned while something in it stays from the left
static bool from_right = false;  // this frame's ui::right_to_left
static float width = 0.f;        // the window's, x is width - x in it then

static ImGuiID active_id = 0;    // the item being held
static bool active_alive = false; // it was there this frame
static int active_frame = -1;     // the frame it was clicked
static ImGuiID hovered_id = 0;   // the first item to be hovered this frame, the ones after it under the mouse aren't
static t_surface* hovered = nullptr;      // the surface under the mouse, from where they were last frame
static ImGuiID wheel_target = 0;          // the surface the mouse wheel scrolls
static const ImGuiID void_id = ~0u;       // held: a click that landed on no item, nothing hovers until it's let go

struct t_popup {
	ImGuiID id;
	int open_frame;
	int begin_frame = -1;
	ImGuiID opener = 0;    // the item it was opened from, the keyboard goes back to it when it closes
	bool keyboard = false; // opened with the keyboard, which then goes into it
	bool modal = false;
};
static std::vector<t_popup> popups; // open ones, the top one last
static int popup_depth = 0;         // popups being drawn

struct t_focusable {
	ImGuiID id;
	ImRect rect;
	t_surface* surface;
	int level; // the popup level it's in, 0 outside of popups
	bool text; // item_text
};
static std::vector<t_focusable> focusables; // this frame's items the keyboard can go to, in the order they were drawn
static ImGuiID focus_id = 0;       // the item the keyboard is on
static int focus_from = -1;        // where it was among the last frame's
static int focus_level = 0;        // the popup level it's in
static bool focus_visible = false; // a key put it there, the ring shows
static ImGuiID focus_default = 0;  // default_focus() this frame
static int focus_default_level = 0;
static ImGuiID focus_next = 0;     // focus()
static ImGuiID activate_id = 0;    // enter or space was pressed on it, its button() is pressed this frame
static ImGuiID pressed_id = 0;     // what button() said was pressed this frame
static bool pressed_by_key = false;
static ImGuiID edit_id = 0;        // the item being typed into, the keyboard is on it
static ImRect edit_cursor;         // text_cursor() this frame
static bool edit_cursor_set = false;
static std::array<size_t, 3> last_place{}; // of the keyboard at the last frame's end: focus_id, edit_id and how many popups there were
static bool take_next = false;      // take_keys()
static std::vector<int> taken;
static std::array<bool, 8> keys_taken{}; // focus_key() took them this frame, they don't move the keyboard. from page_up to down, their codes are in a row
static ImGuiID paging = 0;          // the surface that page down and the like sent on, the keyboard goes to what's going to be at paged_to
static ImVec2 paged_to;             // in the window, once it's there

#ifdef CELOSUI_DEBUG
static std::unordered_set<ImGuiID> ids_added;                // this frame's items
static std::unordered_map<ImGuiID, std::string> id_labels;   // what ids were made from, to name them in the log
static std::unordered_set<ImGuiID> ids_logged;
#endif

celosia::core::t_surface::t_surface() : drawlist(&shared) {}

static ImRect flipped(const ImRect& rect, float about) { return ImRect(about - rect.Max.x, rect.Min.y, about - rect.Min.x, rect.Max.y); }
static ImRect in_ui(const ImRect& rect) { return shared.Turned ? flipped(rect, shared.TurnedAbout) : rect; } // from where something is being added to where it is in the ui, it's the same back
static ImRect clip_in_ui(const t_surface* s) { return s->from_left ? flipped(s->clip, s->about) : s->clip; }
static bool shows_in(const ImRect& rect, const t_surface* s) { return shared.Turned == s->from_left ? rect.Overlaps(s->clip) : in_ui(rect).Overlaps(clip_in_ui(s)); } // both are turned about the same place, or neither is

static ImVec2 window_to_ui(ImVec2 pos) { // the pixel right of there is the one left of it then, so it can't be right on the edge
	return from_right && pos.x != -FLT_MAX ? ImVec2(std::nextafter(width - pos.x, -FLT_MAX), pos.y) : pos;
}
static ImVec2 mouse_in_ui() { return window_to_ui(celosia::input::mouse_in_window()); }

bool celosia::core::mirrored() { return from_right && !shared.Turned; }
int celosia::core::arrow(int key) { return !mirrored() ? key : key == keys::left ? keys::right : key == keys::right ? keys::left : key; }
ImVec2 celosia::core::in_window(ImVec2 pos) {
	if (!from_right || pos.x == -FLT_MAX) // that's nowhere
		return pos;
	return ImVec2(shared.Turned ? pos.x + width - shared.TurnedAbout : width - pos.x, pos.y);
}
ImRect celosia::core::in_window(const ImRect& rect) { return from_right ? flipped(in_ui(rect), width) : rect; }
ImVec2 celosia::core::from_window(ImVec2 pos) {
	return shared.Turned && pos.x != -FLT_MAX ? ImVec2(pos.x - width + shared.TurnedAbout, pos.y) : window_to_ui(pos);
}
ImRect celosia::core::clip_in_window(const t_surface* s) { return from_right ? flipped(clip_in_ui(s), width) : s->clip; }
ImRect celosia::core::window_rect() { return in_ui(ImRect(ImVec2(0.f, 0.f), ui::display_size)); }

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
	vertices = drawlist->VtxBuffer.Size;
	constants = (int)effects::constants.size();
	batched = (int)effects::batch.size();
	shared.Mirrored = false;
	shared.Turned = true;
	shared.TurnedAbout = left + right;
	last.rect = in_ui(last.rect);
}

static void flip(ImDrawList* drawlist, int from, float about) { // the vertices from that one on
	for (int i = from; i < drawlist->VtxBuffer.Size; i++)
		drawlist->VtxBuffer.Data[i].pos.x = about - drawlist->VtxBuffer.Data[i].pos.x;
}

celosia::core::from_left::~from_left() { // it was drawn as it should look, mirrored it comes out of the frame's mirroring like that
	if (!drawlist)
		return;
	flip(drawlist, vertices, shared.TurnedAbout);
	effects::mirror(constants, batched, shared.TurnedAbout);
	last.rect = in_ui(last.rect);
	shared.Mirrored = true;
	shared.Turned = false;
}

static void mirror() { // the finished frame
	const float scale = data.FramebufferScale.x;
	for (ImDrawList* list : data.CmdLists) {
		flip(list, 0, width);
		for (ImDrawCmd& command : list->CmdBuffer) // cut off at the same pixels as from the left, which one that's in the middle of a pixel leaves out
			command.ClipRect = ImVec4(width - floorf(command.ClipRect.z * scale) / scale, command.ClipRect.y, width - floorf(command.ClipRect.x * scale) / scale, command.ClipRect.w);
	}
	celosia::effects::mirror(0, 0, width);
}

static t_surface* surface_under(ImVec2 mouse) { // the deepest surface under the mouse, popups blocking the window
	t_surface* root = nullptr;
	for (int i = (int)roots_last.size() - 1; i >= 0 && !root; i--)
		if (roots_last[i]->floating && roots_last[i]->hover_rect.Contains(mouse))
			root = roots_last[i];
	if (root) {}
	else if (!popups.empty()) { // only a popup can be hovered then, clicking anywhere else closes them
		for (int i = (int)popups.size() - 1; i >= 0 && !root; i--) {
			t_surface* popup = celosia::core::find(popups[i].id);
			if (popup && popup->shown && popup->frame == frame_count - 1 && popup->hover_rect.Contains(mouse))
				root = popup;
		}
	}
	else {
		for (int i = (int)roots_last.size() - 1; i >= 0 && !root; i--)
			if (roots_last[i]->kind == t_surface::window && roots_last[i]->hover_rect.Contains(mouse))
				root = roots_last[i];
	}
	for (t_surface* s = root; s; ) { // into the scroll areas, the last one begun is on top
		t_surface* child = nullptr;
		for (int i = (int)s->children.size() - 1; i >= 0 && !child; i--)
			if (s->children[i]->hover_rect.Contains(mouse))
				child = s->children[i];
		if (!child)
			return s;
		s = child;
	}
	return nullptr;
}

void celosia::core::new_frame() {
	frame_count++;
	default_font = style::themes::active.fonts.text.get();
	ImFontAtlas* atlas = default_font->ContainerAtlas;
	shared.Font = default_font;
	shared.FontSize = font_size();
	shared.TexUvWhitePixel = atlas->TexUvWhitePixel;
	shared.TexUvLines = atlas->TexUvLines;
	shared.ClipRectFullscreen = ImVec4(0.f, 0.f, ui::display_size.x, ui::display_size.y);
	shared.Mirrored = from_right = ui::right_to_left;
	shared.Turned = false;
	width = ui::size.x; // like the display's, but it stays when the window is minimized
	shared.CurveTessellationTol = 1.25f;
	shared.SetCircleTessellationMaxError(0.3f);
	shared.InitialFlags = ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;
	if (!(atlas->Flags & ImFontAtlasFlags_NoBakedLines))
		shared.InitialFlags |= ImDrawListFlags_AntiAliasedLinesUseTex;
	if (ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasVtxOffset)
		shared.InitialFlags |= ImDrawListFlags_AllowVtxOffset;

	// the held item lets go once it's gone (its popup closed, its tab switched), or for a click on no item, with the button
	if (active_id == void_id ? !input::mouse_down(input::left) : !active_alive)
		active_id = 0;
	active_alive = false;
	hovered_id = 0;

	hovered = window::over_edge(popups.empty()) ? nullptr : surface_under(mouse_in_ui());
	wheel_target = 0;
	if (input::wheel() != 0.f) // the innermost one under the mouse that can scroll, the window doesn't
		for (t_surface* s = hovered; s && !wheel_target; s = s->parent)
			if (s->kind != t_surface::window && s->scroll_max > 0.f)
				wheel_target = s->id;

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
}

static int find_focusable(ImGuiID id) {
	for (int i = 0; i < (int)focusables.size(); i++)
		if (focusables[i].id == id)
			return i;
	return -1;
}

static int step(int from, int level, int direction) { // the next (1) or previous (-1) item in the level, around the end. from -1: the first or last
	const int count = (int)focusables.size();
	for (int k = 1; k <= count; k++) {
		const int i = from < 0 ? (direction > 0 ? k - 1 : count - k) : ((from + direction * k) % count + count) % count;
		if (focusables[i].level == level)
			return i;
	}
	return -1;
}

static float box_gap(float min_a, float max_a, float min_b, float max_b) { // from a to b on one axis, 0 when they overlap on it
	return min_b > max_a ? min_b - max_a : min_a > max_b ? max_b - min_a : 0.f;
}

static int nearest(int from, int arrow) { // the closest item that way, by the gap between them and then between their centers
	const t_focusable& current = focusables[from];
	const ImVec2 center = current.rect.GetCenter();
	int best = -1;
	float best_gap = FLT_MAX, best_centers = FLT_MAX;
	for (int i = 0; i < (int)focusables.size(); i++) {
		const t_focusable& f = focusables[i];
		if (i == from || f.level != current.level)
			continue;
		if (f.surface != current.surface && !f.rect.Overlaps(clip_in_ui(f.surface))) // in another surface only what shows, in its own it scrolls into view
			continue;
		// which way it is: along the gap between the boxes, or between the centers when they overlap
		ImVec2 d(box_gap(current.rect.Min.x, current.rect.Max.x, f.rect.Min.x, f.rect.Max.x), box_gap(current.rect.Min.y, current.rect.Max.y, f.rect.Min.y, f.rect.Max.y));
		const float gap = ImFabs(d.x) + ImFabs(d.y);
		const ImVec2 c = f.rect.GetCenter() - center;
		const float centers = ImFabs(c.x) + ImFabs(c.y);
		if (d.x == 0.f && d.y == 0.f)
			d = c;
		const int way = ImFabs(d.x) > ImFabs(d.y) ? (d.x > 0.f ? celosia::keys::right : celosia::keys::left) : (d.y > 0.f ? celosia::keys::down : celosia::keys::up);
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

static void scroll_into_view(t_surface* s, ImRect rect) { // with a little room around it. then what it's in, in what that's in
	const float room = celosia::style::general::spacing.y + 3.f * celosia::style::scale;
	for (; s && s->kind != t_surface::window; s = s->parent) {
		const ImRect& view = s->parent ? s->inner : s->clip;
		const float before = s->scroll_target;
		rect.TranslateY(s->scroll - before); // it may still be on its way there
		if (rect.Min.y - room < view.Min.y)
			s->scroll_target = ImMax(before + rect.Min.y - room - view.Min.y, 0.f);
		else if (rect.Max.y + room > view.Max.y)
			s->scroll_target = ImMin(before + rect.Max.y + room - view.Max.y, ImMax(s->scroll_max, before)); // a list may have sent it further already, it grew
		rect.TranslateY(before - s->scroll_target);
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
	const auto scrolls = [&](const t_surface* s) { return s->kind != t_surface::window && s->scroll_max > 0.f && s->shown && s->frame == frame_count && (!popup || is_in(s, popup)); };
	for (t_surface* s : { current ? current->surface : nullptr, hovered })
		for (; s; s = s->parent)
			if (scrolls(s))
				return s;
	t_surface* largest = nullptr;
	for (const auto& entry : surfaces)
		if (scrolls(entry.second.get()) && (!largest || entry.second->clip.GetArea() > largest->clip.GetArea()))
			largest = entry.second.get();
	return largest ? largest : popup; // in a menu they still go to the first and the last
}

static void page(t_surface* s, const t_focusable* current, int key) { // current: the one the keyboard is on, it goes along when that's in there
	using namespace celosia;
	const float height = s->inner.GetHeight(), before = s->scroll_target;
	const bool all = key == keys::home || key == keys::end, down = key == keys::page_down || key == keys::end;
	const float by = all ? s->scroll_max : ImMax(height - core::font_size() * 2.f, height * 0.5f); // a little of what was there stays
	s->scroll_target = ImClamp(before + (down ? by : -by), 0.f, s->scroll_max);
	if (all) // not through all of a long list
		s->scroll_eased = down ? ImMax(s->scroll_eased, s->scroll_max - height) : ImMin(s->scroll_eased, height);
	if (!current || !is_in(current->surface, s))
		return;
	if (paging != s->id) // otherwise it's still on its way from the last time
		paged_to = current->rect.GetCenter() + ImVec2(0.f, s->scroll - before);
	paging = s->id;
	if (all || s->scroll_target == before) // it goes to the last one, or the first
		paged_to.y = down ? s->clip.Max.y : s->clip.Min.y;
	paged_to.y = ImClamp(paged_to.y, s->clip.Min.y, s->clip.Max.y);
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
		ImRect rect = focusables[i].rect;
		rect.TranslateY(s->scroll - s->scroll_target);
		if (!is_in(focusables[i].surface, s) || rect.Max.y <= s->clip.Min.y || rect.Min.y >= s->clip.Max.y)
			continue;
		const float gap = ImFabs(box_gap(rect.Min.x, rect.Max.x, paged_to.x, paged_to.x)) + ImFabs(box_gap(rect.Min.y, rect.Max.y, paged_to.y, paged_to.y));
		if (gap < best_gap) {
			best_gap = gap;
			best = i;
		}
	}
	// a long list only has the rows that show, others may turn up on the way
	if (ImFabs(s->scroll - s->scroll_target) >= 1.f && (best < 0 || best_gap > focusables[best].rect.GetHeight()))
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
		if (input::key_pressed(arrow) && !keys_taken[arrow - keys::page_up]) {
			const int found = here && focus_visible ? nearest(current, core::arrow(arrow)) : -1;
			next = !here ? step(-1, level, 1) : found >= 0 ? found : current;
		}
	for (int key = keys::page_up; next < 0 && !typing && !modifier && key <= keys::home; key++)
		if (input::key_pressed(key) && !keys_taken[key - keys::page_up]) {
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

	if (focus_visible && !core::typing() && current >= 0 && focusables[current].level == level && (input::key_pressed(keys::enter, false) || input::key_pressed(keys::space, false))) {
		activate_id = focus_id;
		scroll_into_view(focusables[current].surface, focusables[current].rect); // it may have been scrolled away
	}
}

static ImRect ring;
static float ring_alpha = 0.f;

static void draw_ring() { // around the item the keyboard is on, sliding from the last one, fading in and out
	using namespace celosia;
	const int i = focus_id ? find_focusable(focus_id) : -1;
	const bool show = core::keyboard_nav && focus_visible && i >= 0 && !core::typing(); // a text box shows it by itself
	ring_alpha = animations::functions::calc_smooth(ring_alpha, show ? 1.f : 0.f, style::themes::active.color_speed);
	if (i < 0 || ring_alpha < 0.01f || !focusables[i].surface->shown)
		return;

	const t_focusable& f = focusables[i];
	const style::t_look::t_ring& look = style::themes::active.focus;
	const float margin = look.gap * style::scale, thickness = look.thickness * style::scale;
	ImRect goal = f.rect;
	goal.Expand(margin);
	if (ring_alpha < 0.05f) // coming in, it starts where it goes
		ring = goal;
	const float speed = look.speed;
	ring = ImRect(animations::functions::calc_smooth(ring.Min.x, goal.Min.x, speed), animations::functions::calc_smooth(ring.Min.y, goal.Min.y, speed),
		animations::functions::calc_smooth(ring.Max.x, goal.Max.x, speed), animations::functions::calc_smooth(ring.Max.y, goal.Max.y, speed));

	ImDrawList* drawlist = &f.surface->drawlist; // over everything in its surface, a little past its edges
	ImRect clip = clip_in_ui(f.surface);
	clip.Expand(margin + thickness);
	ImVec4 color = look.color.get();
	color.w *= ring_alpha;
	drawlist->PushClipRect(clip.Min, clip.Max);
	drawlist->AddRect(ring.Min, ring.Max, ImColor(color), (float)style::general::rounding + margin, 0, thickness);
	drawlist->PopClipRect();
}

static void add_to_draw_data(t_surface* s) {
	data.AddDrawList(&s->drawlist);
	for (t_surface* child : s->children)
		add_to_draw_data(child);
}

void celosia::core::end_frame() {
	widgets::draw_over();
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
	input::settle(stayed && !activate_id && (!pressed_id || pressed_id == edit_id)); // what a press does may only show in the next one
	last_place = place;
	if (input::settled()) // the keys that waited for it go on
		platform::set_text_input(edit_cursor_set && input::focused() ? &edit_cursor : nullptr);
	draw_ring();
	accessibility::end_frame(stayed);

	data.Clear();
	data.Valid = true;
	data.DisplayPos = ImVec2(0.f, 0.f);
	data.DisplaySize = ui::display_size;
	data.FramebufferScale = ui::framebuffer_scale;
	for (t_surface* root : roots)
		if (root->shown)
			add_to_draw_data(root);
	if (from_right)
		mirror();
	roots_last = roots;

	for (auto& entry : surfaces) { // what hasn't been drawn for a while keeps its scroll, its draw list lets go of its memory
		t_surface* s = entry.second.get();
		if (s->frame < frame_count && s->drawlist.VtxBuffer.Capacity > 0 && ui::time - s->last_used > animations::forget_after)
			s->drawlist._ClearFreeMemory();
	}
}

ImDrawData* celosia::core::draw_data() { return &data; }
int celosia::core::frame() { return frame_count; }

static ImGuiID seed() { return stack.empty() ? 0 : stack.back()->id_stack.back(); }
ImGuiID celosia::core::id(const char* label) {
	const ImGuiID id = ImHashStr(label, 0, seed());
#ifdef CELOSUI_DEBUG
	if (!id_labels.contains(id))
		id_labels[id] = label;
#endif
	return id;
}
ImGuiID celosia::core::id(int n) { return ImHashData(&n, sizeof(n), seed()); }
void celosia::core::push_id(const char* label) { stack.back()->id_stack.push_back(id(label)); }
void celosia::core::push_id(int n) { stack.back()->id_stack.push_back(id(n)); }
void celosia::core::pop_id() { stack.back()->id_stack.pop_back(); }

void celosia::core::repeated_id([[maybe_unused]] ImGuiID id) {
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

ImFont* celosia::core::font() { return default_font ? default_font : style::themes::active.fonts.text.get(); }
float celosia::core::font_size() { return ImMax(1.f, font()->FontSize * font()->Scale); }
float celosia::core::frame_height() { return font_size() + style::frame::size_padding.y * 2.f; }

t_surface* celosia::core::surface() { return stack.empty() ? nullptr : stack.back(); }

t_surface* celosia::core::find(ImGuiID id) {
	const auto it = surfaces.find(id);
	return it != surfaces.end() ? it->second.get() : nullptr;
}

ImDrawList* celosia::core::drawlist() { return &stack.back()->drawlist; }
ImVec2 celosia::core::cursor() { return stack.back()->cursor; }

void celosia::core::set_cursor(ImVec2 local) {
	t_surface* s = stack.back();
	s->cursor = s->pos - ImVec2(0.f, s->scroll) + local;
}

void celosia::core::same_line(float spacing) {
	t_surface* s = stack.back();
	s->cursor = ImVec2(s->cursor_line_end.x + (spacing < 0.f ? style::general::spacing.x : spacing), s->cursor_line_end.y);
	s->line_height = s->line_height_last;
	s->line_text_offset = s->line_text_offset_last;
	s->same_line = true;
}

static ImVec2 region_max(const t_surface* s) { // the bottom right of where content goes, scrolled along with it
	if (s->in_cell)
		return s->cell.Max;
	return ImVec2(s->pos.x + s->size.x - s->padding.x - (s->scrollbar ? celosia::style::scrollbar::width : 0.f), s->pos.y - s->scroll + s->size.y - s->padding.y);
}

ImVec2 celosia::core::available() { return region_max(stack.back()) - stack.back()->cursor; }
ImVec2 celosia::core::room() {
	const t_surface* s = stack.back();
	const float margin = s->in_cell ? 0.f : ImMax(s->margin - (s->scrollbar ? style::scrollbar::width : 0.f), 0.f);
	return ImMax(available() - ImVec2(margin, 0.f), ImVec2(0.f, 0.f));
}
float celosia::core::item_width() { return item_width(0.f); }
float celosia::core::item_width(float label) {
	const t_surface* s = stack.back();
	if (s->in_cell && s->cell_fills)
		return IM_TRUNC(ImMax(s->cell.GetWidth() - (label > 0.f ? style::general::inner_spacing.x + label : 0.f), 4.f));
	return IM_TRUNC(s->item_width);
}
float celosia::core::fill_width(float width) {
	const t_surface* s = stack.back();
	return s->in_cell && s->cell_fills ? ImMax(s->cell.GetWidth(), 4.f) : width;
}
float celosia::core::line_end() { return stack.back()->work.Max.x; }
float celosia::core::text_offset() { return stack.back()->line_text_offset; }

ImVec2 celosia::core::item_size(ImVec2 size, float default_w, float default_h) {
	const t_surface* s = stack.back();
	const ImVec2 max = region_max(s);
	size.x = size.x == 0.f ? default_w : size.x < 0.f ? ImMax(4.f, max.x - s->cursor.x + size.x) : size.x;
	size.y = size.y == 0.f ? default_h : size.y < 0.f ? ImMax(4.f, max.y - s->cursor.y + size.y) : size.y;
	return size;
}

void celosia::core::layout(const ImVec2& size, float text_baseline) {
	t_surface* s = stack.back();
	const float spacing = style::general::spacing.y;
	// an item whose text sits higher than the line's so far grows down by the difference, the text lines up
	const float baseline_offset = text_baseline >= 0.f ? ImMax(0.f, s->line_text_offset - text_baseline) : 0.f;
	const float line_top = s->same_line ? s->cursor_line_end.y : s->cursor.y;
	const float line_height = ImMax(s->line_height, s->cursor.y - line_top + size.y + baseline_offset);

	s->cursor_line_end = ImVec2(s->cursor.x + size.x, line_top);
	s->cursor = ImVec2(IM_TRUNC(s->in_cell ? s->cell.Min.x : s->pos.x + s->padding.x), IM_TRUNC(line_top + line_height + spacing)); // the next line, on whole pixels
	s->cursor_max = ImVec2(ImMax(s->cursor_max.x, s->cursor_line_end.x), ImMax(s->cursor_max.y, s->cursor.y - spacing));
	s->line_height_last = line_height;
	s->line_height = 0.f;
	s->line_text_offset_last = ImMax(s->line_text_offset, text_baseline);
	s->line_text_offset = 0.f;
	s->same_line = false;
}

void celosia::core::layout(const ImRect& bb, float text_baseline) { layout(bb.GetSize(), text_baseline); }

// one surface for each measure() inside another, and for the scroll areas begun in one
static std::vector<std::unique_ptr<t_surface>> scratch;
static int scratch_used = 0, measures = 0;
static std::vector<celosia::core::t_last> last_before; // of each measure

static t_surface* push_scratch() {
	if (scratch_used == (int)scratch.size())
		scratch.push_back(std::make_unique<t_surface>());
	t_surface* s = scratch[scratch_used++].get();
	s->drawlist._ResetForNewFrame(); // for what draws without asking whether it shows
	s->drawlist.PushTextureID(celosia::core::font()->ContainerAtlas->TexID);
	s->drawlist.PushClipRect(ImVec2(0.f, 0.f), ImVec2(0.f, 0.f));
	s->clip = s->hover_rect = ImRect();
	s->children.clear();
	s->shown = false;
	s->from_left = shared.Turned;
	s->about = shared.TurnedAbout;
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
	s->inner = from->inner, s->work = from->work, s->content = from->content;
	s->scroll = from->scroll, s->scroll_max = from->scroll_max, s->scrollbar = from->scrollbar;
	s->item_width = from->item_width;
	s->margin = from->margin;
	s->in_cell = from->in_cell, s->cell_fills = from->cell_fills, s->cell = from->cell;
	s->from_left = from->from_left, s->about = from->about;
	s->cursor = s->cursor_start = s->cursor_max = s->cursor_line_end = from->cursor;
	s->line_height = s->line_height_last = s->line_text_offset = s->line_text_offset_last = 0.f;
	s->same_line = false;
}

ImVec2 celosia::core::end_measure() {
	const t_surface* s = stack.back();
	const ImVec2 size = s->cursor_max - s->cursor_start;
	stack.pop_back();
	scratch_used--;
	measures--;
	last = last_before.back();
	last_before.pop_back();
	return size;
}

bool celosia::core::measuring() { return measures > 0; }

celosia::core::t_cell_before celosia::core::begin_cell(const ImRect& cell, bool fills) {
	t_surface* s = stack.back();
	const t_cell_before before = { s->cursor, s->cursor_max, s->cursor_line_end, s->line_height, s->line_height_last, s->line_text_offset, s->line_text_offset_last, s->same_line, s->in_cell, s->cell_fills, s->cell, s->work };
	s->in_cell = true;
	s->cell_fills = fills;
	s->cell = cell;
	s->work.Min.x = cell.Min.x;
	s->work.Max.x = cell.Max.x;
	s->cursor = s->cursor_max = s->cursor_line_end = cell.Min;
	s->line_height = s->line_height_last = s->line_text_offset = s->line_text_offset_last = 0.f;
	s->same_line = false;
	return before;
}

ImVec2 celosia::core::end_cell(const t_cell_before& before) {
	t_surface* s = stack.back();
	const ImVec2 size = s->cursor_max - s->cell.Min;
	s->cursor = before.cursor, s->cursor_max = before.cursor_max, s->cursor_line_end = before.cursor_line_end;
	s->line_height = before.line_height, s->line_height_last = before.line_height_last;
	s->line_text_offset = before.line_text_offset, s->line_text_offset_last = before.line_text_offset_last;
	s->same_line = before.same_line, s->in_cell = before.in_cell, s->cell_fills = before.cell_fills;
	s->cell = before.cell, s->work = before.work;
	return size;
}

bool celosia::core::add(const ImRect& bb, ImGuiID id, int flags) {
	if (measuring())
		return false;
	const bool takes_focus = id != 0 && !disabled && !(flags & item_no_focus);
	last = { id, bb, stack.back(), takes_focus };
#ifdef CELOSUI_DEBUG
	if (id != 0 && !ids_added.insert(id).second)
		repeated_id(id);
#endif
	if (id != 0 && id == active_id)
		active_alive = true;
	if (takes_focus) // clipped ones too, the keyboard scrolls to them
		focusables.push_back({ id, in_ui(bb), stack.back(), popup_depth, (flags & item_text) != 0 });
	// clipped away it's left out, unless it's held: a slider dragged out of view keeps following the mouse. or pressed with enter
	return shows_in(bb, stack.back()) || (id != 0 && (id == active_id || id == activate_id || id == reached));
}

bool celosia::core::hoverable(const ImRect& bb, ImGuiID id) {
	if (measuring())
		return false;
	t_surface* s = stack.back();
	if (s != hovered)
		return false;
	ImRect visible = in_ui(bb);
	visible.ClipWith(clip_in_ui(s));
	if (!visible.Contains(mouse_in_ui()))
		return false;
	if ((hovered_id != 0 && hovered_id != id) || (active_id != 0 && active_id != id))
		return false;
	if (id != 0)
		hovered_id = id;
	return true;
}

bool celosia::core::over_last() {
	if (measuring() || !last.surface || last.surface != hovered)
		return false;
	ImRect visible = in_ui(last.rect);
	visible.ClipWith(clip_in_ui(last.surface));
	return visible.Contains(mouse_in_ui()) && (active_id == 0 || (last.id != 0 && active_id == last.id));
}

bool celosia::core::button(const ImRect& bb, ImGuiID id, bool* out_hovered, bool* out_held, int flags) {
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
		if (!(flags & item_no_focus)) { // the keyboard carries on from here
			focus_id = id;
			focus_level = popup_depth;
			edit(flags & item_text ? id : 0);
		}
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

bool celosia::core::focused(ImGuiID id) { return keyboard_nav && focus_visible && focus_id == id && !disabled && !measuring(); }

bool celosia::core::focus_key(ImGuiID id, int key) {
	key = arrow(key);
	if (!focused(id) || !input::focused() || !input::key_pressed(key))
		return false;
	if (key >= keys::page_up && key <= keys::down)
		keys_taken[key - keys::page_up] = true;
	return true;
}

bool celosia::core::step_value(ImGuiID id, float* v, float from, float to, float step, bool upright) {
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
		value = ImClamp(value, ImMin(from, to), ImMax(from, to));
	return std::exchange(*v, value) != value;
}

void celosia::core::edit(ImGuiID id) {
	if (id == edit_id)
		return;
	input::end_composition(); // what it was putting together was for the last one
	edit_id = id;
	if (id && id != focus_id) {
		focus_id = id;
		focus_level = popup_depth;
	}
}

bool celosia::core::editing(ImGuiID id) { return id != 0 && edit_id == id && focus_id == id && focus_level == (int)popups.size() && !disabled && !measuring(); }
bool celosia::core::typing() { return edit_id != 0 && edit_id == focus_id && focus_level == (int)popups.size(); }

void celosia::core::take_keys() { take_next = true; }
const std::vector<int>& celosia::core::taken_keys() { return taken; }

void celosia::core::text_cursor(const ImRect& rect) {
	edit_cursor = in_window(rect);
	edit_cursor_set = true;
}

void celosia::core::press(ImGuiID id) { activate_id = id; }
void celosia::core::focus(ImGuiID id) { focus_next = id; }
void celosia::core::show(ImGuiID surface, const ImRect& rect) {
	if (t_surface* s = find(surface))
		scroll_into_view(s, rect);
}
ImGuiID celosia::core::keyboard_item() { return focus_level == (int)popups.size() && find_focusable(focus_id) >= 0 ? focus_id : 0; }

int celosia::core::item_count() { return (int)focusables.size(); }
int celosia::core::keyboard_from() { return focus_from; }
bool celosia::core::keyboard_goes(ImGuiID surface, float* y) {
	const t_surface* s = paging == surface ? find(paging) : nullptr;
	if (s)
		*y = paged_to.y + s->scroll_target - s->scroll;
	return s != nullptr;
}

bool celosia::core::keyboard_in(int from) {
	for (int i = from; focus_id != 0 && i < (int)focusables.size(); i++)
		if (focusables[i].id == focus_id)
			return true;
	return false;
}

void celosia::core::default_focus(ImGuiID id) {
	if (measuring())
		return;
	focus_default = id;
	focus_default_level = popup_depth;
}

ImGuiID celosia::core::active() { return active_id == void_id ? 0 : active_id; }
bool celosia::core::activated(ImGuiID id) { return active_id == id && active_frame == frame_count; }
ImGuiStorage* celosia::core::storage() { return &storage_values; }
void celosia::core::hover(ImGuiID id) { hovered_id = id; }

t_surface* celosia::core::begin_surface(ImGuiID id, t_surface::e_kind kind, ImVec2 pos, ImVec2 size, ImVec2 padding) {
	if (measuring()) { // what's in a scroll area doesn't change how much room it takes
		t_surface* s = push_scratch();
		s->kind = kind;
		s->id = id;
		s->id_stack.assign(1, id);
		s->pos = ImTrunc(pos), s->size = size, s->padding = padding;
		s->before = last;
		s->scroll = s->scroll_max = 0.f, s->scrollbar = false, s->content = ImVec2(0.f, 0.f);
		s->inner = ImRect(s->pos, s->pos + size);
		s->work = ImRect(s->pos + padding, s->pos + size - padding);
		s->item_width = IM_TRUNC(size.x * 0.65f);
		s->in_cell = false;
		s->margin = 0.f;
		s->cursor = s->cursor_start = s->cursor_max = s->cursor_line_end = s->work.Min;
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
	s->floating = false;
	s->before = last;
	s->id = id;
	s->parent = kind == t_surface::scroll_area ? surface() : nullptr;
	(s->parent ? s->parent->children : roots).push_back(s);
	s->children.clear();
	s->id_stack.assign(1, id);
	s->frame = frame_count;
	s->last_used = ui::time;
	s->shown = !(kind == t_surface::popup && appearing) && (!s->parent || s->parent->shown);
	s->pos = ImTrunc(pos);
	s->size = size;
	s->padding = padding;
	s->from_left = shared.Turned;
	s->about = shared.TurnedAbout;
	s->item_width = kind == t_surface::popup ? IM_TRUNC(font_size() * 16.f) : IM_TRUNC(size.x * 0.65f);

	if (s->scale != style::scale) { // it's on another monitor now, and still scrolled to the same place
		const float larger = created ? 1.f : style::scale / s->scale;
		s->content *= larger;
		s->scroll *= larger, s->scroll_target *= larger, s->scroll_eased *= larger;
		s->scale = style::scale;
	}

	// a scrollbar when last frame's content didn't fit
	s->scrollbar = kind != t_surface::window && !created && s->content.y + padding.y * 2.f > size.y;
	s->inner = ImRect(s->pos, s->pos + size - ImVec2(s->scrollbar ? style::scrollbar::width : 0.f, 0.f));
	s->scroll_max = ImMax(0.f, s->content.y + padding.y * 2.f - s->inner.GetHeight());
	s->scroll = ImMin(s->scroll, s->scroll_max);

	// what's around it clips it: the viewport, a scroll area also what it's in. the hover rect is the part that shows
	const ImRect host = s->parent ? in_ui(clip_in_ui(s->parent)) : window_rect();
	s->hover_rect = ImRect(s->pos, s->pos + size);
	s->hover_rect.ClipWith(host);
	s->hover_rect = in_ui(s->hover_rect);

	ImDrawList& dl = s->drawlist;
	dl._ResetForNewFrame();
	dl.PushTextureID(font()->ContainerAtlas->TexID);
	dl.PushClipRect(host.Min, host.Max, false);
	if (kind == t_surface::window)
		dl.AddRectFilled(s->pos, s->pos + size, style::window::background_color(), style::window::rounding());

	stack.push_back(s);
	s->clip = host; // the scrollbar is outside of where the content goes
	if (wheel_target == id)
		scroll_by(s, input::wheel());
	if (kind != t_surface::window) {
		if (s->scrollbar)
			scrollbar(s);
		// eased towards where the wheel or the scrollbar sent it, on whole pixels
		s->scroll_target = ImClamp(s->scroll_target, 0.f, s->scroll_max);
		s->scroll_eased = s->scrollbar ? animations::functions::calc_smooth(ImMin(s->scroll_eased, s->scroll_max), s->scroll_target, style::general::scroll_speed) : s->scroll_target;
		s->scroll = ImMin(IM_ROUND(ImMax(s->scroll_eased, 0.f)), s->scroll_max);
	}

	// items are clipped half the padding in from the sides
	const float inset = IM_TRUNC(padding.x * 0.5f);
	s->clip = ImRect(ImTrunc(ImVec2(0.5f + s->inner.Min.x + inset, 0.5f + s->inner.Min.y)), ImTrunc(ImVec2(0.5f + s->inner.Max.x - inset, 0.5f + s->inner.Max.y)));
	s->clip.ClipWithFull(host);
	dl.PushClipRect(s->clip.Min, s->clip.Max, true);

	s->work.Min = ImTrunc(s->inner.Min - ImVec2(0.f, s->scroll) + padding);
	s->work.Max = s->work.Min + ImVec2(ImMax(0.f, size.x - padding.x * 2.f - (s->scrollbar ? style::scrollbar::width : 0.f)), ImMax(s->content.y, size.y - padding.y * 2.f));
	s->cursor_start = s->pos + padding - ImVec2(0.f, s->scroll);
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
	s->content = ImVec2(IM_TRUNC(s->cursor_max.x - s->cursor_start.x), IM_TRUNC(s->cursor_max.y - s->cursor_start.y));
	s->drawlist.PopClipRect();
	if (s->kind == t_surface::popup)
		popup::border(s);
	if (s->from_left) // its effects are with the ones of what it's in
		flip(&s->drawlist, 0, s->about);
	stack.pop_back();
	last = s->before;
}

void celosia::core::open_popup(ImGuiID id, bool keyboard, bool modal) {
	if (measuring())
		return;
	if ((int)popups.size() > popup_depth && popups[popup_depth].id == id)
		return; // already open
	popups.resize(popup_depth); // a popup opened at a level replaces the ones that were open there and over it
	popups.push_back({ id, frame_count, -1, pressed_id ? pressed_id : focus_id, keyboard || (pressed_id && pressed_by_key), modal });
}

bool celosia::core::popup_open(ImGuiID id) { return !measuring() && (int)popups.size() > popup_depth && popups[popup_depth].id == id; }
void celosia::core::close_popups(int level) {
	level = ImMax(level, 0);
	if (level >= (int)popups.size())
		return;
	if (focus_level > level) { // the keyboard was in what closes, it goes back to what opened it
		focus_id = popups[level].opener;
		focus_level = level;
	}
	popups.resize(level);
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

void celosia::core::begin_popup() {
	popups[popup_depth].begin_frame = frame_count;
	popup_depth++;
}

void celosia::core::end_popup() { popup_depth--; }

static const celosia::ui::t_kept surfaces_kept(data, surfaces, stack, roots, roots_last, frame_count, default_font, storage_values, from_right, width, active_id, active_alive, active_frame, hovered_id, hovered, wheel_target, popups, popup_depth, scratch, scratch_used, measures, last_before);
static const celosia::ui::t_kept keyboard_kept(focusables, focus_id, focus_from, focus_level, focus_visible, focus_default, focus_default_level, focus_next, activate_id, pressed_id, pressed_by_key, edit_id, edit_cursor, edit_cursor_set, last_place, take_next, taken, keys_taken, paging, paged_to, ring, ring_alpha);
