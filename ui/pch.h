// precompiled header, force-included into every project source file (the backends and the font data don't use it)
// only add headers that rarely change here, editing this file rebuilds everything

#pragma once
#define _CRT_SECURE_NO_WARNINGS

#ifdef _WIN32
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#endif

#include <cassert>
#include <cfloat>
#include <cstring>
#include <iostream>
#include <array>
#include <cstdint>
#include <cmath>
#include <string>
#include <string_view>
#include <unordered_map>
#include <map>
#include <vector>

#include "basics.h"
#include "resources/typeface.h"

// the types and the small functions go by their own names in the whole library
using celosia::t_id, celosia::t_rgba, celosia::t_texture, celosia::t_drawlist, celosia::t_typeface, celosia::t_character;
using celosia::t_buffer, celosia::t_vertex, celosia::t_index, celosia::t_draw, celosia::t_draw_data, celosia::t_draw_frame, celosia::reset_drawing, celosia::widest_line;
using celosia::t_vec2, celosia::t_vec4, celosia::t_color, celosia::t_rect;
using celosia::smaller, celosia::larger, celosia::clamp, celosia::lerp, celosia::saturate;
using celosia::whole, celosia::rounded, celosia::floored, celosia::length_squared, celosia::dot, celosia::pi;
using celosia::rgba, celosia::white, celosia::packed, celosia::to_hsv, celosia::from_hsv;
using celosia::hash, celosia::hash_bytes, celosia::hash_of;
using celosia::last_character, celosia::no_character, celosia::read_character, celosia::write_character;
using celosia::count;
