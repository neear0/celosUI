#include "scene.h"

// the window most scenes are of: a tab with a lot of widgets, and one with settings. it stays as it is, so what's measured can be
// compared with what it was before

static float color[4] = { celosia::style::general::main_color.value.x, celosia::style::general::main_color.value.y, celosia::style::general::main_color.value.z, celosia::style::general::main_color.value.w };

static void widgets_tab() {
    using namespace celosia;
    render::groupbox::begin("Buttons", "", render::groupbox::e_group_layout::four);
    for (int i = 0; i < 20; i++)
        if (widgets::button(("Button " + std::to_string(i)).c_str()))
            debug::log("Button " + std::to_string(i) + " has been hit");
    render::groupbox::end();

    render::groupbox::begin("Checkboxes", "", render::groupbox::e_group_layout::four);
    for (int i = 0; i < 20; i++)
        widgets::checkbox_map(("Checkbox " + std::to_string(i)).c_str());
    render::groupbox::end();

    render::groupbox::begin("Inputs", "", render::groupbox::e_group_layout::four);
    const char* items[] = { "Item A", "Item B", "Item C" };
    widgets::combo("Combo", &variables::config::ints["demo_combo"], items, count(items), count(items));
    widgets::slider_float("Slider", &variables::config::floats["demo_slider"], 0.f, 100.f, "%.0f");
    widgets::toggle("Toggle", &variables::config::bools["demo_toggle"]);
    widgets::text_box("Text", &variables::config::strings["demo_text"], { .hint = "Type here" });
    render::groupbox::end();

    render::groupbox::begin("Image", "", render::groupbox::e_group_layout::four);
    const t_vec2 picture = resources::images::get("test").size; // as big as fits in the groupbox, keeping its aspect
    const t_vec2 room = core::available();
    if (picture.x > 0.f && picture.y > 0.f) {
        const float fit = smaller(1.f, smaller(room.x / picture.x, room.y / picture.y));
        if (fit > 0.f)
            widgets::image("test", picture * fit, 8.f * style::scale);
    }
    render::groupbox::end();
}

static void appearance_tab() {
    using namespace celosia;
    render::groupbox::begin("Style", "Theme, accent, titles, grain, the keyboard and the direction");
    const char* themes[] = { "Dark", "Light", "Graphite" };
    const style::themes::t_theme* const all[] = { &style::themes::dark, &style::themes::light, &style::themes::graphite };
    int theme = 0;
    for (int i = 0; i < count(all); i++)
        if (style::themes::active.name == all[i]->name)
            theme = i;
    if (widgets::segmented("Theme", &theme, themes, count(themes)))
        style::themes::set(*all[theme]);

    widgets::swatches("##accent", color, style::presets::accents, count(style::presets::accents));
    core::same_line(style::general::inner_spacing.x);
    widgets::color_edit("Accent", color, false, style::limits::saturation_min, style::limits::value_min);
    style::general::main_color = { color[0], color[1], color[2], color[3] };

    const char* titles[] = { "Full", "Minimal" };
    int title = style::groupbox::title_style == style::groupbox::minimal ? 1 : 0;
    if (widgets::segmented("Titles", &title, titles, count(titles)))
        style::groupbox::title_style = title == 1 ? style::groupbox::minimal : style::groupbox::full;

    const bool flat = style::themes::active.name == style::themes::graphite.name; // it has no grain and no glass
    {
        widgets::disabled off(flat);
        bool grain = style::window::noise > 0.f && !flat;
        if (widgets::toggle("Film grain", &grain))
            style::window::noise = grain ? style::presets::noise : 0.f;
    }
    core::same_line(style::frame::size_padding.x * 2.f);
    widgets::toggle("Keyboard navigation", &core::keyboard_nav); // tab, the arrows, enter, space and escape, see core.h
    core::same_line(style::frame::size_padding.x * 2.f);
    widgets::toggle("From right to left", &ui::right_to_left); // all of it, for arabic and hebrew
    render::groupbox::end();

    render::groupbox::begin("Glass", "What shows through the window");
    widgets::disabled off(flat);
    if (platform::blur_supported()) { // otherwise there's only the shader background
        const char* backgrounds[] = { "Blur", "Shader" };
        int background = style::window::background == style::window::shader ? 1 : 0;
        if (widgets::segmented("Background", &background, backgrounds, count(backgrounds))) {
            style::window::background = background == 1 ? style::window::shader : style::window::blur;
            platform::set_blur(style::window::background == style::window::blur);
        }
    }

    const char* glass_names[count(style::presets::glass)];
    for (int i = 0; i < count(style::presets::glass); i++)
        glass_names[i] = style::presets::glass[i].name;
    int glass = style::presets::glass_current();
    if (widgets::segmented("Glass", &glass, glass_names, count(glass_names)))
        style::presets::set_glass(style::presets::glass[glass]);

    widgets::slider_float("Glass blur", &style::window::glass_blur, style::limits::glass_blur_min * style::scale, style::limits::glass_blur_max * style::scale, "%.0f px");
    if (style::window::background == style::window::blur) // the shader background is opaque, there's nothing behind to see
        widgets::slider_float("Glass opacity", &style::window::glass_opacity, style::limits::glass_opacity_min, 1.f, "%.2f");
    render::groupbox::end();
}

static void sidebar() {
    using namespace celosia;
    t_drawlist* drawlist_window = core::drawlist();
    render::panel(drawlist_window, t_vec2(0, style::titlebar::height), t_vec2(style::sidebar::width, ui::size.y), style::themes::active.background_darker, style::window::rounding());
    core::set_cursor(t_vec2(style::general::padding.x, style::titlebar::height));
    scroll_area::begin("Sidebar", t_vec2(style::sidebar::width - style::general::padding.x, ui::size.y - style::titlebar::height));

    render::tabs({ "Widgets", "Appearance" });

    scroll_area::end();
}

void scene::window() {
    using namespace celosia;
    const t_vec2 pos(0.f, 0.f);
    celosia::window::begin(variables::title.name.c_str(), pos, ui::size);

    render::background();
    render::titlebar();
    sidebar();

    render::groupbox::area(t_rect(t_vec2(style::sidebar::width, style::titlebar::height), ui::size)); // right of the sidebar
    render::begin_tab_content();
    if (ui::tab_current == "Widgets") // the tab being drawn, see ui::tab_current
        widgets_tab();
    else if (ui::tab_current == "Appearance")
        appearance_tab();
    render::end_tab_content();

    celosia::window::end();
}
