#include "../ui.h"
#include "breaks.h"
#if __has_include(<celosui_fonts/optional.h>) // written by cmake, for CELOSUI_CJK, CELOSUI_SCRIPTS and CELOSUI_COLOR_EMOJI
#include <celosui_fonts/optional.h>
#else
static void add_optional_fonts() {}
#endif

// in a file of its own, so an app that adds its own fonts instead doesn't have these linked into it

void celosia::initialize::fonts() {
    using namespace resources::font_data;
    namespace fonts = resources::fonts;
    fonts::add("default", { poppins_regular, poppins_regular_size, 16.f }); // the first one is what everything without a font uses
    fonts::add("default_smaller", { poppins_regular, poppins_regular_size, 14.f });
    fonts::add("title", { poppins_bold, poppins_bold_size, 24.f });
    fonts::add("bold", { poppins_bold, poppins_bold_size, 16.f });
    fonts::add("italic", { poppins_italic, poppins_italic_size, 16.f });
    fonts::add("bold_italic", { .data = poppins_bold, .data_size = poppins_bold_size, .size = 16.f, .italic = true });
    fonts::add("mono", { jetbrains_mono, jetbrains_mono_size, 14.f }); // as big as "default" looks

    fonts::add_fallback(noto_sans, noto_sans_size);
    fonts::add_fallback(noto_math, noto_math_size);
    fonts::add_fallback(noto_symbols, noto_symbols_size);
    fonts::add_fallback(jetbrains_mono, jetbrains_mono_size); // the lines of boxes and tables
    fonts::add_fallback(noto_emoji, noto_emoji_size, 1.2f);
    add_optional_fonts();
}
