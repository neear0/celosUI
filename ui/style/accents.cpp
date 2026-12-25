#include "../ui.h"

celosia::t_color celosia::t_color::hsv(float h, float s, float v, float a) {
	t_color color(0.f, 0.f, 0.f, a);
	from_hsv(h, s, v, color.value.x, color.value.y, color.value.z);
	return color;
}

t_color celosia::style::themes::rgb_accent(t_color clr) { // a neighbouring hue, a little more saturated, for gradients from the main color
	float h, s, v;
	to_hsv(clr.value.x, clr.value.y, clr.value.z, h, s, v);
	h = fmodf(h + 0.02f, 1.f);
	s = smaller(s * 1.3f, 1.f);
	return t_color::hsv(h, s, v, clr.value.w);
}

t_color celosia::style::themes::rgb_intensity(t_color clr, float percentage) {
	return t_color(clr.value.x * percentage, clr.value.y * percentage, clr.value.z * percentage, clr.value.w);
}

static float linear(float channel) { // srgb to linear light
	return channel <= 0.04045f ? channel / 12.92f : powf((channel + 0.055f) / 1.055f, 2.4f);
}

float celosia::style::themes::luminance(t_color clr) { // how bright a color looks, 0 black to 1 white
	return 0.2126f * linear(clr.value.x) + 0.7152f * linear(clr.value.y) + 0.0722f * linear(clr.value.z);
}

float celosia::style::themes::contrast(t_color a, t_color b) { // 1 for the same brightness up to 21 for black on white
	const float la = luminance(a), lb = luminance(b);
	return (larger(la, lb) + 0.05f) / (smaller(la, lb) + 0.05f);
}

t_color celosia::style::themes::readable(t_color clr, t_color background, float contrast_min) {
	if (contrast(clr, background) >= contrast_min)
		return clr;
	// lighter towards white on a dark background, darker towards black on a light one, as little as gets there
	const t_vec4 target = luminance(background) < 0.18f ? t_vec4(1, 1, 1, clr.value.w) : t_vec4(0, 0, 0, clr.value.w);
	float low = 0.f, high = 1.f;
	for (int i = 0; i < 10; i++) { // all the way to the target always gets there, halving keeps the least mix found that does, to a thousandth
		const float mid = (low + high) * 0.5f;
		if (contrast(lerp(clr.value, target, mid), background) >= contrast_min)
			high = mid;
		else
			low = mid;
	}
	return lerp(clr.value, target, high);
}

t_color celosia::style::themes::text_on(t_color fill) { // dark or white, whichever stands out more from fill
	const float dark = accessibility::more_contrast ? 0.f : 0.15f;
	const t_color dark_text(dark, dark, dark), white_text(1.f, 1.f, 1.f);
	return contrast(fill, dark_text) > contrast(fill, white_text) ? dark_text : white_text;
}
