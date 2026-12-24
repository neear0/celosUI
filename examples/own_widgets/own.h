#pragma once
#include <ui/ui.h>

// widgets an app made itself, own.cpp has them from the simplest to one with a value and a look that can be changed
bool lamp(const char* label, bool* on);
void sparkline(const char* label, const float* values, int count);
bool rating(const char* label, int* stars);
bool knob(const char* label, float* v, float min, float max, const char* format = "%.0f");

struct t_knob_look { // what the knob is drawn with. its tones follow the theme, and style::scoped changes them like CelosUI's own
	celosia::style::t_tone track = celosia::style::t_tone(celosia::style::tones::text).alpha(0.15f);
	celosia::style::t_tone fill = celosia::style::tones::accent;
	float thickness = 4.f; // at scale 1
};
inline t_knob_look knob_look;

void own_widgets(); // the window
