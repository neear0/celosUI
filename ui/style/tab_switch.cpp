#include "../ui.h"

static void fade(t_drawlist* drawlist, int vtx_begin, int vtx_end, float alpha) { // scales the alpha of what's already in the draw list
	for (int i = vtx_begin; i < vtx_end; i++) {
		t_rgba& col = drawlist->vertices[i].color;
		const t_rgba a = (t_rgba)(((col >> 24) & 0xFF) * alpha + 0.5f);
		col = (col & ~0xFF000000u) | (a << 24);
	}
}

static std::string tab_old;
static float progress = 0.f; // 0 shows the tab, 1 has it covered and moved down all the way
static bool fading_out = false;

void celosia::animations::functions::tab_switch() {
	static const t_id spacing = animations::key("groupbox_active_spacing");

	if (tab_old.empty()) // the first tab is shown at once
		tab_old = ui::tab_active;

	if (tab_old != ui::tab_active) {
		fading_out = true; // from wherever it is, so picking another tab mid-switch doesn't jump
		tab_old = ui::tab_active;

		debug::log("tab switch animation activated");
	}

	if (accessibility::less_motion) {
		fading_out = false;
		progress = 0.f;
		ui::tab_current = ui::tab_active;
	}
	else if (fading_out) {
		progress = smaller(progress + delta_time / style::frame::tab_switch_out, 1.f);
		if (progress >= 1.f) {
			fading_out = false;
			ui::tab_current = ui::tab_active; // the new groupboxes appear while covered
		}
	}
	else if (progress > 0.f)
		progress = larger(progress - delta_time / style::frame::tab_switch_in, 0.f);

	if (progress > 0.f || ui::tab_current != ui::tab_active) {
		const style::scoped who(core::costs::because, "switching tabs");
		ui::animate();
	}

	// eased so it starts and stops gently instead of at full speed
	const float amount = progress * progress * (3.f - 2.f * progress);
	animations::snap(spacing, amount * style::frame::tab_switch_animation_max);

	// the tab fades instead of being covered: a cover in the background color would flash opaque over the os blur.
	// the effect shaders multiply by the vertex alpha too, so the gradients, glass and grain fade along with the rest
	if (amount > 0.f && render::tab_content.drawlist) {
		const float alpha = 1.f - amount;
		fade(render::tab_content.drawlist, render::tab_content.vtx_begin, render::tab_content.vtx_end, alpha);
		for (t_drawlist* child : render::tab_content.children)
			fade(child, 0, child->vertices.size(), alpha);
	}
}

static const celosia::ui::t_kept kept(tab_old, progress, fading_out);
