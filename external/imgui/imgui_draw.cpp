// dear imgui, v1.90.1 WIP
// (font code)

/*

Index of this file:

// [SECTION] ImFont

*/

#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif

#ifndef IMGUI_DEFINE_MATH_OPERATORS
#define IMGUI_DEFINE_MATH_OPERATORS
#endif

#include "imgui.h"
#ifndef IMGUI_DISABLE
#include "imgui_internal.h"
#include "../../ui/render/draw_list.h"

#include <stdio.h>      // vsnprintf, sscanf, printf

// Visual Studio warnings
#ifdef _MSC_VER
#pragma warning (disable: 4127)     // condition expression is constant
#pragma warning (disable: 4505)     // unreferenced local function has been removed (stb stuff)
#pragma warning (disable: 4996)     // 'This function or variable may be unsafe': strcpy, strdup, sprintf, vsnprintf, sscanf, fopen
#pragma warning (disable: 26451)    // [Static Analyzer] Arithmetic overflow : Using operator 'xxx' on a 4 byte value and then casting the result to a 8 byte value. Cast the value to the wider type before calling operator 'xxx' to avoid overflow(io.2).
#pragma warning (disable: 26812)    // [Static Analyzer] The enum type 'xxx' is unscoped. Prefer 'enum class' over 'enum' (Enum.3). [MSVC Static Analyzer)
#endif

// Clang/GCC warnings with -Weverything
#if defined(__clang__)
#if __has_warning("-Wunknown-warning-option")
#pragma clang diagnostic ignored "-Wunknown-warning-option"         // warning: unknown warning group 'xxx'                      // not all warnings are known by all Clang versions and they tend to be rename-happy.. so ignoring warnings triggers new warnings on some configuration. Great!
#endif
#pragma clang diagnostic ignored "-Wunknown-pragmas"                // warning: unknown warning group 'xxx'
#pragma clang diagnostic ignored "-Wold-style-cast"                 // warning: use of old-style cast                            // yes, they are more terse.
#pragma clang diagnostic ignored "-Wfloat-equal"                    // warning: comparing floating point with == or != is unsafe // storing and comparing against same constants ok.
#pragma clang diagnostic ignored "-Wglobal-constructors"            // warning: declaration requires a global destructor         // similar to above, not sure what the exact difference is.
#pragma clang diagnostic ignored "-Wsign-conversion"                // warning: implicit conversion changes signedness
#pragma clang diagnostic ignored "-Wzero-as-null-pointer-constant"  // warning: zero as null pointer constant                    // some standard header variations use #define NULL 0
#pragma clang diagnostic ignored "-Wcomma"                          // warning: possible misuse of comma operator here
#pragma clang diagnostic ignored "-Wreserved-id-macro"              // warning: macro name is a reserved identifier
#pragma clang diagnostic ignored "-Wdouble-promotion"               // warning: implicit conversion from 'float' to 'double' when passing argument to function  // using printf() is a misery with this as C++ va_arg ellipsis changes float to double.
#pragma clang diagnostic ignored "-Wimplicit-int-float-conversion"  // warning: implicit conversion from 'xxx' to 'float' may lose precision
#pragma clang diagnostic ignored "-Wreserved-identifier"            // warning: identifier '_Xxx' is reserved because it starts with '_' followed by a capital letter
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wpragmas"                  // warning: unknown option after '#pragma GCC diagnostic' kind
#pragma GCC diagnostic ignored "-Wunused-function"          // warning: 'xxxx' defined but not used
#pragma GCC diagnostic ignored "-Wdouble-promotion"         // warning: implicit conversion from 'float' to 'double' when passing argument to function
#pragma GCC diagnostic ignored "-Wconversion"               // warning: conversion to 'xxxx' from 'xxxx' may alter its value
#pragma GCC diagnostic ignored "-Wstack-protector"          // warning: stack protector not protecting local variables: variable length buffer
#pragma GCC diagnostic ignored "-Wclass-memaccess"          // [__GNUC__ >= 8] warning: 'memset/memcpy' clearing/writing an object of type 'xxxx' with no trivial copy-assignment; use assignment or value-initialization instead
#endif

//-----------------------------------------------------------------------------
// [SECTION] ImFont
//-----------------------------------------------------------------------------

ImFont::ImFont(ImFontAtlas* atlas, float size)
{
    ContainerAtlas = atlas;
    FontSize = size;
    Scale = 1.0f;
    ClearGlyphs();
}

void ImFont::ClearGlyphs()
{
    for (float& advance : Advances)
        advance = -1.0f;
    memset(Direct, 0xFF, sizeof(Direct));
    for (int* page : Pages)
        if (page)
            IM_FREE(page);
    Pages.clear();
    Glyphs.clear();
}

void ImFont::AddGlyph(unsigned int c, const ImFontGlyph& glyph)
{
    const int index = Glyphs.Size;
    Glyphs.push_back(glyph);
    Glyphs.back().Codepoint = c;
    if (c < DirectCount)
    {
        Direct[c] = index;
        Advances[c] = glyph.AdvanceX;
        return;
    }
    const int page = (int)(c >> 8);
    if (page >= Pages.Size)
        Pages.resize(page + 1, NULL);
    if (!Pages[page])
    {
        Pages[page] = (int*)IM_ALLOC(256 * sizeof(int));
        memset(Pages[page], 0xFF, 256 * sizeof(int));
    }
    Pages[page][c & 0xFF] = index;
}

const ImFontGlyph* ImFont::FindGlyph(unsigned int c) const
{
    for (int tries = 0; ; tries++)
    {
        const int page = (int)(c >> 8);
        const int index = c < DirectCount ? Direct[c] : page < Pages.Size && Pages.Data[page] ? Pages.Data[page][c & 0xFF] : -1;
        if (index >= 0)
            return &Glyphs.Data[index];
        IM_ASSERT(tries == 0 && "LoadGlyph() has to add the glyph");
        ContainerAtlas->LoadGlyph(const_cast<ImFont*>(this), c);
    }
}

// The character at s and its length. c is its first byte
static inline int ImTextNextChar(const ImFontAtlas* atlas, unsigned int* c, const char* s, const char* text_end)
{
    int length = 1;
    if (*c >= 0x80)
        length = celosia::read_character(c, s, text_end);
    if (atlas->JoinChars != NULL && s + length < text_end && (*c >= 0x1F000 || (unsigned char)s[length] == 0xEF || (unsigned char)s[length] == 0xE2 || (unsigned char)s[length] == 0xF0))
        if (int joined = atlas->JoinChars(s, text_end, c))
            return joined;
    return length;
}

// Wrapping skips upcoming blanks
static inline const char* CalcWordWrapNextLineStartA(const char* text, const char* text_end)
{
    while (text < text_end && ImCharIsBlankA(*text))
        text++;
    if (text < text_end && *text == '\n')
        text++;
    return text;
}

// Where the line ends that's too wide, text_end when none is. ContainerAtlas->LastLineBreak() knows where a line can break,
// what can't be broken and doesn't fit is cut anywhere
const char* ImFont::CalcWordWrapPositionA(float scale, const char* text, const char* text_end, float wrap_width) const
{
    IM_ASSERT(text_end != NULL);
    wrap_width /= scale; // We work with unscaled widths to avoid scaling every characters
    const char* line = text;
    float line_width = 0.0f;
    for (const char* s = text; s < text_end; )
    {
        unsigned int c = (unsigned int)(unsigned char)*s;
        const char* next_s = s + ImTextNextChar(ContainerAtlas, &c, s, text_end);
        if (c == '\n')
        {
            line = next_s;
            line_width = 0.0f;
        }
        else if (c != '\r')
        {
            line_width += GetCharAdvance(c);
            if (line_width > wrap_width && !ImCharIsBlankW(c)) // Blanks hang over the end
            {
                const char* next_line = ContainerAtlas->LastLineBreak(line, s, text_end);
                if (next_line == line)
                    return s > line ? s : next_s; // At least a character, or this never ends
                const char* line_end = next_line;
                while (line_end > line && ImCharIsBlankA(line_end[-1]))
                    line_end--;
                return line_end > line ? line_end : next_line;
            }
        }
        s = next_s;
    }
    return text_end;
}

ImVec2 ImFont::CalcTextSizeA(float size, float max_width, float wrap_width, const char* text_begin, const char* text_end, const char** remaining) const
{
    if (!text_end)
        text_end = text_begin + strlen(text_begin); // FIXME-OPT: Need to avoid this.

    const float line_height = size;
    const float scale = size / FontSize;
    const bool word_wrap_enabled = (wrap_width > 0.0f);
    const char* s = text_begin;
    float line_width = 0.0f;

    // Nearly all text is one line of ASCII. The rest of this function is for what comes after it
    if (!word_wrap_enabled && max_width == FLT_MAX)
    {
        float last_width = 0.0f;
        for (; s < text_end && (unsigned char)(*s - 32) < 96 && Advances[(unsigned char)*s] >= 0.0f; s++)
        {
            last_width = line_width;
            line_width += Advances[(unsigned char)*s] * scale;
        }
        if (s == text_end)
        {
            if (remaining)
                *remaining = s;
            return ImVec2(line_width, line_height);
        }
        if (s > text_begin && (unsigned char)*s >= 0x80) // It may be drawn together with the one before it
        {
            s--;
            line_width = last_width;
        }
    }
    if (ContainerAtlas->ShapedSize != NULL && max_width == FLT_MAX)
    {
        ImVec2 shaped_size;
        if (ContainerAtlas->ShapedSize(const_cast<ImFont*>(this), wrap_width / scale, text_begin, text_end, &shaped_size))
        {
            if (remaining)
                *remaining = text_end;
            return ImVec2(shaped_size.x * scale, shaped_size.y * scale);
        }
    }

    ImVec2 text_size = ImVec2(0, 0);
    const char* word_wrap_eol = NULL;

    while (s < text_end)
    {
        if (word_wrap_enabled)
        {
            // Calculate how far we can render. Requires two passes on the string data but keeps the code simple and not intrusive for what's essentially an uncommon feature.
            if (!word_wrap_eol)
                word_wrap_eol = CalcWordWrapPositionA(scale, s, text_end, wrap_width - line_width);

            if (s >= word_wrap_eol)
            {
                if (text_size.x < line_width)
                    text_size.x = line_width;
                text_size.y += line_height;
                line_width = 0.0f;
                word_wrap_eol = NULL;
                s = CalcWordWrapNextLineStartA(s, text_end); // Wrapping skips upcoming blanks
                continue;
            }
        }

        // Decode and advance source
        const char* prev_s = s;
        unsigned int c = (unsigned int)*s;
        s += ImTextNextChar(ContainerAtlas, &c, s, text_end);

        if (c < 32)
        {
            if (c == '\n')
            {
                text_size.x = ImMax(text_size.x, line_width);
                text_size.y += line_height;
                line_width = 0.0f;
                continue;
            }
            if (c == '\r')
                continue;
        }

        const float char_width = GetCharAdvance(c) * scale;
        if (line_width + char_width >= max_width)
        {
            s = prev_s;
            break;
        }

        line_width += char_width;
    }

    if (text_size.x < line_width)
        text_size.x = line_width;

    if (line_width > 0 || text_size.y == 0.0f)
        text_size.y += line_height;

    if (remaining)
        *remaining = s;

    return text_size;
}

// Note: as with every draw list's drawing function, this expects that the font atlas texture is bound.
void ImFont::RenderText(celosia::t_drawlist* draw_list, float size, const ImVec2& pos, ImU32 col, const ImVec4& clip_rect, const char* text_begin, const char* text_end, float wrap_width, bool cpu_fine_clip) const
{
    if (!text_end)
        text_end = text_begin + strlen(text_begin); // ImGui:: functions generally already provides a valid text_end, so this is merely to handle direct calls.

    // Align to be pixel perfect
    float x = IM_TRUNC(pos.x);
    float y = IM_TRUNC(pos.y);
    if (y > clip_rect.w)
        return;

    const float start_x = x;
    const float scale = size / FontSize;
    if (ContainerAtlas->DrawShaped != NULL && ContainerAtlas->DrawShaped(draw_list, const_cast<ImFont*>(this), scale, pos, col, clip_rect, text_begin, text_end, wrap_width / scale, cpu_fine_clip))
        return;
    const float line_height = FontSize * scale;
    const bool word_wrap_enabled = (wrap_width > 0.0f);

    // Fast-forward to first visible line
    const char* s = text_begin;
    if (y + line_height < clip_rect.y)
        while (y + line_height < clip_rect.y && s < text_end)
        {
            const char* line_end = (const char*)memchr(s, '\n', text_end - s);
            if (word_wrap_enabled)
            {
                // FIXME-OPT: This is not optimal as do first do a search for \n before calling CalcWordWrapPositionA().
                // If the specs for CalcWordWrapPositionA() were reworked to optionally return on \n we could combine both.
                // However it is still better than nothing performing the fast-forward!
                s = CalcWordWrapPositionA(scale, s, line_end ? line_end : text_end, wrap_width);
                s = CalcWordWrapNextLineStartA(s, text_end);
            }
            else
            {
                s = line_end ? line_end + 1 : text_end;
            }
            y += line_height;
        }

    // For large text, scan for the last visible line in order to avoid over-reserving in the call to reserve()
    // Note that very large horizontal line will still be affected by the issue (e.g. a one megabyte string buffer without a newline will likely crash atm)
    if (text_end - s > 10000 && !word_wrap_enabled)
    {
        const char* s_end = s;
        float y_end = y;
        while (y_end < clip_rect.w && s_end < text_end)
        {
            s_end = (const char*)memchr(s_end, '\n', text_end - s_end);
            s_end = s_end ? s_end + 1 : text_end;
            y_end += line_height;
        }
        text_end = s_end;
    }
    if (s == text_end)
        return;

    // Reserve vertices for remaining worse case (over-reserving is useful and easily amortized)
    const int vtx_count_max = (int)(text_end - s) * 4;
    const int idx_count_max = (int)(text_end - s) * 6;
    const celosia::t_drawlist::t_room room = draw_list->reserve(idx_count_max, vtx_count_max);
    celosia::t_vertex* vtx_write = room.vertices;
    celosia::t_index* idx_write = room.indices;
    unsigned int vtx_index = room.first;

    const ImU32 col_untinted = col | ~IM_COL32_A_MASK;
    const char* word_wrap_eol = NULL;

    while (s < text_end)
    {
        if (word_wrap_enabled)
        {
            // Calculate how far we can render. Requires two passes on the string data but keeps the code simple and not intrusive for what's essentially an uncommon feature.
            if (!word_wrap_eol)
                word_wrap_eol = CalcWordWrapPositionA(scale, s, text_end, wrap_width - (x - start_x));

            if (s >= word_wrap_eol)
            {
                x = start_x;
                y += line_height;
                word_wrap_eol = NULL;
                s = CalcWordWrapNextLineStartA(s, text_end); // Wrapping skips upcoming blanks
                continue;
            }
        }

        // Decode and advance source
        unsigned int c = (unsigned int)*s;
        s += ImTextNextChar(ContainerAtlas, &c, s, text_end);

        if (c < 32)
        {
            if (c == '\n')
            {
                x = start_x;
                y += line_height;
                if (y > clip_rect.w)
                    break; // break out of main loop
                continue;
            }
            if (c == '\r')
                continue;
        }

        const ImFontGlyph* glyph = FindGlyph(c);

        float char_width = glyph->AdvanceX * scale;
        if (glyph->Visible)
        {
            // We don't do a second finer clipping test on the Y axis as we've already skipped anything before clip_rect.y and exit once we pass clip_rect.w
            float x1 = x + glyph->X0 * scale;
            float x2 = x + glyph->X1 * scale;
            float y1 = y + glyph->Y0 * scale;
            float y2 = y + glyph->Y1 * scale;
            if (x1 <= clip_rect.z && x2 >= clip_rect.x)
            {
                // Render a character
                float u1 = glyph->U0;
                float v1 = glyph->V0;
                float u2 = glyph->U1;
                float v2 = glyph->V1;

                // CPU side clipping used to fit text in their frame when the frame is too small. Only does clipping for axis aligned quads.
                if (cpu_fine_clip)
                {
                    if (x1 < clip_rect.x)
                    {
                        u1 = u1 + (1.0f - (x2 - clip_rect.x) / (x2 - x1)) * (u2 - u1);
                        x1 = clip_rect.x;
                    }
                    if (y1 < clip_rect.y)
                    {
                        v1 = v1 + (1.0f - (y2 - clip_rect.y) / (y2 - y1)) * (v2 - v1);
                        y1 = clip_rect.y;
                    }
                    if (x2 > clip_rect.z)
                    {
                        u2 = u1 + ((clip_rect.z - x1) / (x2 - x1)) * (u2 - u1);
                        x2 = clip_rect.z;
                    }
                    if (y2 > clip_rect.w)
                    {
                        v2 = v1 + ((clip_rect.w - y1) / (y2 - y1)) * (v2 - v1);
                        y2 = clip_rect.w;
                    }
                    if (y1 >= y2)
                    {
                        x += char_width;
                        continue;
                    }
                }

                // Support for untinted glyphs
                ImU32 glyph_col = glyph->Colored ? col_untinted : col;

                // We are NOT calling quad() here because non-inlined causes too much overhead in a debug builds. Inlined here:
                {
                    vtx_write[0].pos.x = x1; vtx_write[0].pos.y = y1; vtx_write[0].color = glyph_col; vtx_write[0].uv.x = u1; vtx_write[0].uv.y = v1;
                    vtx_write[1].pos.x = x2; vtx_write[1].pos.y = y1; vtx_write[1].color = glyph_col; vtx_write[1].uv.x = u2; vtx_write[1].uv.y = v1;
                    vtx_write[2].pos.x = x2; vtx_write[2].pos.y = y2; vtx_write[2].color = glyph_col; vtx_write[2].uv.x = u2; vtx_write[2].uv.y = v2;
                    vtx_write[3].pos.x = x1; vtx_write[3].pos.y = y2; vtx_write[3].color = glyph_col; vtx_write[3].uv.x = u1; vtx_write[3].uv.y = v2;
                    idx_write[0] = (celosia::t_index)(vtx_index); idx_write[1] = (celosia::t_index)(vtx_index + 1); idx_write[2] = (celosia::t_index)(vtx_index + 2);
                    idx_write[3] = (celosia::t_index)(vtx_index); idx_write[4] = (celosia::t_index)(vtx_index + 2); idx_write[5] = (celosia::t_index)(vtx_index + 3);
                    vtx_write += 4;
                    vtx_index += 4;
                    idx_write += 6;
                }
            }
        }
        x += char_width;
    }

    // Give back unused vertices (clipped ones, blanks)
    draw_list->give_back(idx_count_max - (int)(idx_write - room.indices), vtx_count_max - (int)(vtx_write - room.vertices));
}

#endif // #ifndef IMGUI_DISABLE
