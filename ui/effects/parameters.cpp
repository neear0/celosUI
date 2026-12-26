#include "../ui.h"
#include <algorithm>
#include <charconv>

// a shader's parameters by their names, as text and as code

using namespace celosia;
using namespace celosia::effects;

static const t_parameter* find(const t_fill& fill, std::string_view name) {
    if (fill)
        for (const t_parameter& parameter : fill.shader->parameters)
            if (parameter.name == name)
                return &parameter;
    return nullptr;
}

template<class T> static T get(const t_fill& fill, const t_parameter& parameter) {
    T value;
    memcpy(&value, fill.look + parameter.at, sizeof(value));
    return value;
}

size_t celosia::effects::t_parameter::size() const {
    switch (type) {
        case parameter_float2: return sizeof(t_vec2);
        case parameter_float4: return sizeof(t_vec4);
        case parameter_int: return sizeof(int);
        case parameter_bool: return sizeof(bool);
        case parameter_color: return sizeof(t_tint);
        case parameter_image: return sizeof(t_texture);
        default: return sizeof(float);
    }
}

bool celosia::effects::t_parameter::same(const void* a, const void* b) const {
    if (type != parameter_color)
        return !memcmp(a, b, size());
    t_tint one, two;
    memcpy(&one, a, sizeof(one));
    memcpy(&two, b, sizeof(two));
    return one.from == two.from && (one.from || !memcmp(&one.value, &two.value, sizeof(one.value)));
}

bool celosia::effects::same(const t_fill& a, const t_fill& b) {
    if (!a || !b || a.shader != b.shader)
        return a.shader == b.shader;
    const t_fill one = up_to_date(a), other = up_to_date(b);
    return std::all_of(one.shader->parameters.begin(), one.shader->parameters.end(), [&](const t_parameter& parameter) { return parameter.same(one.look + parameter.at, other.look + parameter.at); });
}

void celosia::effects::look_changed(t_fill& fill) {
    fill.images = 0;
    for (const t_parameter& parameter : fill.shader->parameters)
        if (parameter.type == parameter_image && fill.images < max_textures)
            fill.image[fill.images++] = get<t_texture>(fill, parameter);
        else if (float* const other = !strcmp(parameter.name, "reach") ? &fill.reach : !strcmp(parameter.name, "outside") ? &fill.outside : !strcmp(parameter.name, "fps") ? &fill.fps : nullptr)
            *other = get<float>(fill, parameter);
}

// as text

static std::string text_of(float value) { // as short as it can be read again
    char text[32];
    return std::string(text, std::to_chars(text, text + sizeof(text), value).ptr);
}

static std::string name_of(t_texture texture) { // among the images, empty when it isn't one of them
    for (const auto& [name, image] : resources::images::map)
        if (texture && image.texture == texture)
            return name;
    return "";
}

static const char* name_of(t_color (*from)()) { // among the theme's
    for (const auto& color : theme::all)
        if (color.color == from)
            return color.name;
    return "";
}

std::string celosia::effects::value(const t_fill& given, std::string_view name) {
    const t_fill& fill = up_to_date(given);
    const t_parameter* const parameter = ::find(fill, name);
    if (!parameter)
        return "";
    switch (parameter->type) {
        case parameter_float2: {
            const t_vec2 v = get<t_vec2>(fill, *parameter);
            return text_of(v.x) + " " + text_of(v.y);
        }
        case parameter_float4: {
            const t_vec4 v = get<t_vec4>(fill, *parameter);
            return text_of(v.x) + " " + text_of(v.y) + " " + text_of(v.z) + " " + text_of(v.w);
        }
        case parameter_int: return std::to_string(get<int>(fill, *parameter));
        case parameter_bool: return get<bool>(fill, *parameter) ? "true" : "false";
        case parameter_color: {
            const t_tint tint = get<t_tint>(fill, *parameter);
            return tint.from ? name_of(tint.from) : style::tones::write(tint.value);
        }
        case parameter_image: return name_of(get<t_texture>(fill, *parameter));
        default: {
            const float v = get<float>(fill, *parameter);
            return v == FLT_MAX ? "all" : text_of(v);
        }
    }
}

static bool read_numbers(std::string_view text, float* out, int count) { // no more and no less
    for (int i = 0; i < count; i++) {
        text.remove_prefix(smaller(text.find_first_not_of(' '), text.size()));
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out[i]);
        if (error != std::errc() || !std::isfinite(out[i]))
            return false;
        text.remove_prefix(end - text.data());
        if (!text.empty() && text[0] != ' ')
            return false;
    }
    return text.find_first_not_of(' ') == text.npos;
}

static bool read_color(std::string_view text, t_tint* out) { // one of the theme's, or one of its own
    for (const auto& color : theme::all)
        if (text == color.name) {
            *out = color.color;
            return true;
        }
    style::t_tone tone;
    if (!style::tones::read(tone, text) || std::any_of(tone.color, tone.color + style::tones::role_count, [](float share) { return share != 0.f; }) || std::any_of(tone.opacity, tone.opacity + style::tones::role_count, [](float share) { return share != 0.f; }))
        return false;
    *out = t_vec4(tone.add[0], tone.add[1], tone.add[2], tone.add[3]);
    return true;
}

bool celosia::effects::set_value(t_fill& fill, std::string_view name, std::string_view text) {
    const t_parameter* const parameter = ::find(fill, name);
    if (!parameter)
        return false;
    t_fill changed = up_to_date(fill);
    const auto set = [&](const auto& value) { memcpy(changed.look + parameter->at, &value, sizeof(value)); };
    switch (parameter->type) {
        case parameter_int: {
            int value = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (error != std::errc() || end != text.data() + text.size())
                return false;
            set(value);
            break;
        }
        case parameter_bool:
            if (text != "true" && text != "false")
                return false;
            set(text == "true");
            break;
        case parameter_color: {
            t_tint tint;
            if (!read_color(text, &tint))
                return false;
            set(tint);
            break;
        }
        case parameter_image: {
            const t_texture texture = resources::images::get(text).texture;
            if (!texture && !text.empty())
                return false;
            set(texture);
            break;
        }
        default: {
            float values[4] = {};
            if (name == "reach" && text == "all")
                values[0] = FLT_MAX;
            else if (!read_numbers(text, values, (int)(parameter->size() / sizeof(float))))
                return false;
            memcpy(changed.look + parameter->at, values, parameter->size());
        }
    }
    look_changed(changed);
    fill = changed;
    return true;
}

// as code

static std::string code_of(float value) {
    std::string text = text_of(value);
    if (value == FLT_MAX)
        return "FLT_MAX";
    if (text.find_first_of(".e") == text.npos)
        text += '.';
    return text + 'f';
}

static std::string code_of(const t_fill& fill, const t_parameter& parameter) {
    switch (parameter.type) {
        case parameter_float2: {
            const t_vec2 v = get<t_vec2>(fill, parameter);
            return "t_vec2(" + code_of(v.x) + ", " + code_of(v.y) + ")";
        }
        case parameter_float4: {
            const t_vec4 v = get<t_vec4>(fill, parameter);
            return "t_vec4(" + code_of(v.x) + ", " + code_of(v.y) + ", " + code_of(v.z) + ", " + code_of(v.w) + ")";
        }
        case parameter_color: {
            const t_tint tint = get<t_tint>(fill, parameter);
            if (tint.from)
                return std::string("effects::theme::") + name_of(tint.from);
            const t_rgba c = packed(tint.value);
            char text[48];
            const int size = snprintf(text, sizeof(text), "t_color(%u, %u, %u", c & 0xFF, c >> 8 & 0xFF, c >> 16 & 0xFF);
            snprintf(text + size, sizeof(text) - size, c >> 24 < 255 ? ", %u)" : ")", c >> 24);
            return text;
        }
        case parameter_image: {
            const std::string name = name_of(get<t_texture>(fill, parameter));
            return name.empty() ? "/* its picture */" : "resources::images::get(\"" + name + "\").texture";
        }
        case parameter_float:
        case parameter_pixels: return code_of(get<float>(fill, parameter));
        default: return value(fill, parameter.name);
    }
}

std::string celosia::effects::as_code(const t_fill& given) {
    if (!given || !given.shader->make)
        return "";
    const t_fill fill = up_to_date(given), usual = up_to_date(*given.shader);
    std::string out;
    for (const t_parameter& parameter : fill.shader->parameters)
        if (!parameter.same(fill.look + parameter.at, usual.look + parameter.at))
            out += (out.empty() ? " ." : ", .") + std::string(parameter.name) + " = " + code_of(fill, parameter);
    return std::string("shaders::") + fill.shader->name + "{" + out + (out.empty() ? "}" : " }");
}
