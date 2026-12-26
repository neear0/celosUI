#include "../ui.h"

using namespace celosia;

static t_id held_in = 0; // the keys that were picked there are still held, the app only has them once they aren't
static int held = 0;

static bool any_held() {
    for (const int key : { held, (int)keys::control, (int)keys::shift, (int)keys::alt, (int)keys::super, keys::super + 1 })
        if (input::key_down(key))
            return true;
    return false;
}

static int pick(const std::vector<input::t_typed>& typed, bool plain, t_shortcut* out) { // the first ones that can be some, 0 when there are none. otherwise the key
    for (size_t i = 0; i < typed.size(); i++) {
        const input::t_typed& one = typed[i];
        if (one.key == keys::control || one.key == keys::shift || one.key == keys::alt || one.key == keys::super || one.key == keys::super + 1 || (one.alt && i + 1 < typed.size() && typed[i + 1].character))
            continue;
        *out = { one.control, one.shift, one.alt, one.super, one.key };
        const bool same = (one.key >= '0' && one.key <= '9') || (one.key >= 'A' && one.key <= 'Z') || (one.key >= keys::pad_0 && one.key < keys::pad_0 + 16); // in every layout
        if (const unsigned int sign = same ? 0 : shortcuts::sign_on(one.key); sign > ' ') {
            out->key = 0;
            out->sign = sign;
        }
        const bool safe = one.control || one.alt || one.super || (one.key >= keys::f1 && one.key < keys::f1 + 24) || plain;
        if (safe && !shortcuts::written(*out).empty())
            return one.key;
    }
    return 0;
}

bool celosia::widgets::shortcut(const char* label, std::string* keys, const t_shortcut_options& options) {
    static std::string showing;
    const t_id id = core::id(label);
    const bool picking = core::editing(id) && input::focused();
    bool changed = false;
    if (held_in == id && !any_held())
        held_in = 0;
    if (picking && !core::trial) {
        shortcuts::picked_in = core::frame();
        t_shortcut now;
        const int none = input::take(keys::backspace) ? keys::backspace : input::take(keys::del) ? keys::del : 0;
        if (const int key = none ? none : pick(input::typed(), options.plain, &now)) {
            std::string to = shortcuts::written(now);
            changed = to != *keys;
            *keys = std::move(to);
            held_in = id;
            held = key;
            core::edit(0);
        }
    }
    else if (held_in == id)
        shortcuts::picked_in = core::frame();

    if (picking && core::editing(id)) {
        showing = shortcuts::written({ input::key_down(keys::control), input::key_down(keys::shift), input::key_down(keys::alt), input::key_down(keys::super) || input::key_down(keys::super + 1), 'A' });
        showing.pop_back(); // what's held already
    }
    else
        showing = *keys;
    text_box(label, &showing, { .hint = picking ? shortcuts::words.press : shortcuts::words.none, .read_only = true, .width = options.width });
    return changed;
}

static const ui::t_kept kept(held_in, held);
