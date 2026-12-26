#include "garden.h"

using namespace celosia;

// the tabs with their icons, the way to everything else, and what the last frames took

static void icon(t_drawlist* drawlist, const char* page, t_vec2 center, float size, t_rgba color, float amount) { // about 18 wide at size 1
	using namespace demo;
	const float thick = 1.6f * style::scale;
	const auto at = [&](float x, float y) { return center + t_vec2(x, y) * size; };
	if (page == pages[0]) { // a flame
		drawlist->path_to(at(0.f, -9.f));
		drawlist->path_curve(at(1.f, -4.f), at(6.5f, -2.f), at(5.5f, 4.f), 10);
		drawlist->path_curve(at(5.f, 8.f), at(-5.f, 8.f), at(-5.5f, 4.f), 12);
		drawlist->path_curve(at(-6.f, 0.f), at(-2.f, -2.f), at(0.f, -9.f), 10);
		drawlist->stroke(color, thick, true);
		drawlist->fill_circle(at(0.f, 3.5f), (1.f + 1.4f * amount) * size, color);
	}
	else if (page == pages[1]) // sparks
		for (int i = 0; i < 7; i++) {
			const float angle = i * 2.39996f, out = 2.6f * sqrtf((float)i) * (1.f + 0.2f * amount);
			drawlist->fill_circle(at(cosf(angle) * out, sinf(angle) * out), (2.1f - 0.17f * i) * size, color);
		}
	else if (page == pages[2]) // one that bursts
		for (int i = 0; i < 8; i++) {
			const float angle = i * pi / 4.f, in = 3.f + amount;
			drawlist->line(at(cosf(angle) * in, sinf(angle) * in), at(cosf(angle) * 7.5f, sinf(angle) * 7.5f), color, thick);
		}
	else if (page == pages[3]) // rows
		for (int i = 0; i < 3; i++) {
			drawlist->fill_circle(at(-6.f, -5.f + 5.f * i), 1.5f * size, color);
			drawlist->line(at(-2.f, -5.f + 5.f * i), at(7.f, -5.f + 5.f * i), color, thick);
		}
	else if (page == pages[4]) { // a triangle, what everything on a graphics card is made of
		const t_vec2 points[] = { at(0.f, -7.f), at(7.5f, 6.f), at(-7.5f, 6.f) };
		drawlist->polyline(points, 3, color, thick, true);
		drawlist->fill_circle(at(0.f, 2.f), (1.f + 1.2f * amount) * size, color);
	}
	else { // half in the light
		drawlist->circle(center, 7.f * size, color, thick);
		drawlist->path_arc(center, 7.f * size, -pi / 2.f, pi / 2.f, 16);
		drawlist->fill_path(color);
	}
}

static void draw_tab(const widgets::t_item& item) {
	const float rounding = (float)style::general::rounding, on = item.amount;
	t_drawlist* const drawlist = item.drawlist;
	const style::t_tone text = style::tones::text, accent = style::tones::accent;
	if (item.hovered > 0.01f || on > 0.01f)
		drawlist->fill_rect(item.rect.min, item.rect.max, text.alpha(0.05f * item.hovered + 0.07f * on), rounding);
	if (on > 0.01f) {
		const float tall = item.rect.height() * 0.42f * on, wide = 3.f * style::scale;
		const t_vec2 min(item.rect.min.x, item.rect.center().y - tall * 0.5f), max = min + t_vec2(wide, tall);
		effects::glow(drawlist, min, max, accent.alpha(0.6f * on), wide * 0.5f, 10.f * style::scale);
		drawlist->fill_rect(min, max, accent, wide * 0.5f);
	}
	const t_color color = text.alpha(0.62f + 0.38f * larger(on, item.hovered)).mix(accent.alpha(1.f), 0.f);
	const char* page = demo::pages[0];
	for (const char* const each : demo::pages)
		if (!strcmp(each, item.label))
			page = each;
	const t_vec2 center(item.rect.min.x + 24.f * style::scale, item.rect.center().y);
	icon(drawlist, page, center, style::scale, on > 0.5f ? (t_rgba)accent : (t_rgba)color, larger(on, item.hovered));
	render::text::draw_aligned(drawlist, t_vec2(center.x + 20.f * style::scale, item.rect.min.y), item.rect.max, t_vec2(0.f, 0.5f), color, item.label);
}

void demo::sleepless(const t_rect& rect) { // it only changes in frames that are drawn anyway, or it would be what keeps the window awake
	static struct { std::string text; double next = 0.0; float shown[48] = {}; } now;
	static const ui::t_kept kept(now);
	t_drawlist* const drawlist = core::drawlist();
	const auto& frames = core::costs::frames();
	const bool rests = garden.step <= 0.f || frames.size() < 8;
	const style::t_tone text = style::tones::text;
	const float line = core::font_size();
	if (rests) {
		render::text::draw(drawlist, rect.min, text.alpha(0.8f), "Resting");
		render::text::draw(drawlist, rect.min + t_vec2(0.f, line), text.alpha(0.5f), "No frame without a reason", nullptr, style::themes::active.fonts.small_text.get());
		return;
	}
	constexpr int shown = count(now.shown);
	if (garden.time >= now.next && !core::trial) {
		now.next = garden.time + 0.25;
		const int many = smaller((int)frames.size(), 60);
		float took = 0.f;
		for (int i = 0; i < many; i++) {
			const auto& frame = frames[frames.size() - 1 - i];
			took += frame.build + frame.compare;
		}
		const double seconds = frames.back().at - frames[frames.size() - many].at;
		char line_of[64];
		snprintf(line_of, sizeof(line_of), "%.1f ms, %.0f a second", took / many, seconds > 0.0 ? (many - 1) / seconds : 0.0);
		now.text = line_of;
		for (int i = 0; i < shown; i++) {
			const int at = (int)frames.size() - shown + i;
			now.shown[i] = at >= 0 ? frames[at].build + frames[at].compare : 0.f;
		}
	}
	render::text::draw(drawlist, rect.min, text.alpha(0.8f), "A frame is built in", nullptr, style::themes::active.fonts.small_text.get());
	render::text::draw(drawlist, rect.min + t_vec2(0.f, line * 0.95f), text, now.text.c_str());
	const float top = rect.min.y + line * 2.3f, tall = rect.max.y - top, each = rect.width() / shown;
	for (int i = 0; i < shown; i++) {
		const float high = clamp(now.shown[i] / 8.f, 0.04f, 1.f) * tall; // all of it is half of what there's time for at 60 a second
		drawlist->fill_rect(t_vec2(rect.min.x + each * i, rect.max.y - high), t_vec2(rect.min.x + each * i + larger(1.f, each * 0.55f), rect.max.y), style::t_tone(style::tones::accent).alpha(0.35f + 0.65f * i / shown));
	}
}

void demo::sidebar() {
	const float scale = style::scale, left = style::general::padding.x, bottom = ui::size.y - 16.f * scale;
	core::set_cursor(t_vec2(left, style::titlebar::height + 6.f * scale));
	scroll_area::begin("Sidebar", t_vec2(style::sidebar::width - left, ui::size.y - style::titlebar::height - 176.f * scale));
	{
		const style::scoped own(style::drawing::tab, draw_tab);
		render::tabs({ pages[0], pages[1], pages[2], pages[3], pages[4], pages[5] });
	}
	scroll_area::end();

	core::set_cursor(t_vec2(left, bottom - 146.f * scale));
	if (widgets::button("Do anything", t_vec2(style::sidebar::width - left * 2.f, 0.f)))
		open_actions();
	widgets::tooltip("Ctrl+K");
	sleepless(t_rect(t_vec2(left + 6.f * scale, bottom - 84.f * scale), t_vec2(style::sidebar::width - left - 6.f * scale, bottom)));
}
