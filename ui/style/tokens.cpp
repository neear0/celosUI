#include "../ui.h"

using celosia::style::t_tone;
using celosia::style::tones::role_count;

t_tone t_tone::alpha(float alpha) const {
	t_tone out = *this;
	for (float& o : out.opacity)
		o = 0.f;
	out.add[3] = alpha;
	return out;
}

t_tone t_tone::mix(const t_tone& other, float amount) const {
	t_tone out = *this;
	for (int i = 0; i < role_count; i++)
		out.color[i] = color[i] * (1.f - amount) + other.color[i] * amount;
	for (int i = 0; i < 3; i++)
		out.add[i] = add[i] * (1.f - amount) + other.add[i] * amount;
	return out;
}

t_tone t_tone::brightness(float factor) const {
	t_tone out = *this;
	for (float& c : out.color)
		c *= factor;
	for (int i = 0; i < 3; i++)
		out.add[i] *= factor;
	return out;
}

ImVec4 t_tone::get() const {
	ImVec4 out(add[0], add[1], add[2], add[3]);
	for (int i = 0; i < role_count; i++) {
		if (color[i] == 0.f && opacity[i] == 0.f)
			continue;
		const ImVec4& c = tones::colors[i];
		out.x += c.x * color[i];
		out.y += c.y * color[i];
		out.z += c.z * color[i];
		out.w += c.w * opacity[i];
	}
	out.w *= style::opacity;
	return out;
}
