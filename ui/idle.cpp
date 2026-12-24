#include "ui.h"

// drawing only when there's something new to show. every frame is still built, but one that comes out the same as the last
// isn't given to the gpu, and once a few in a row did with nothing easing the window waits for an event before it builds
// another. so nothing has to say that it changed: a hovered button, an app's own animation or a new line of text all end
// up in the draw lists. effects that move by themselves say when they go on (animate_in()), in between it waits as well

struct t_look_of { uint64_t all, still; }; // hashes of a frame, still: without the times of the effects
static t_look_of shown = {};     // the frame on screen
static bool must_show = true;    // redraw()
static bool easing = false;      // animate()
static float change_in = FLT_MAX, change_in_next = FLT_MAX; // animate_in(), of the last frame and the one being built
static int same_frames = 0;      // in a row
static bool presented = true;    // the last frame was shown, which waited for the display
static bool behind = false;      // what's on screen is, show(false) came by
static bool waits = false;       // it's idle, or minimized
static celosia::ui::e_cursor cursor_shown = celosia::ui::cursor_arrow;
static std::string titled;       // variables::title, of the last frame
static constexpr int settled = 3; // popups and scroll areas are sized by the frame before, so a change can take a few to show
static std::chrono::steady_clock::time_point built;

static uint64_t mix(uint64_t hash, uint64_t value) {
    hash = (hash ^ value) * 0x9E3779B97F4A7C15ull;
    return hash ^ (hash >> 32);
}

static uint64_t mix(uint64_t hash, const void* data, size_t size) { // eight bytes at a time, it goes over every vertex
    const unsigned char* bytes = (const unsigned char*)data;
    for (; size >= 8; bytes += 8, size -= 8) {
        uint64_t value;
        memcpy(&value, bytes, 8);
        hash = mix(hash, value);
    }
    uint64_t rest = size;
    for (; size > 0; size--)
        rest = rest << 8 | bytes[size - 1];
    return mix(hash, rest);
}

static t_look_of hash_frame(const ImDrawData* data) {
    uint64_t hash = mix(0, &data->DisplaySize, sizeof(data->DisplaySize));
    hash = mix(hash, &data->FramebufferScale, sizeof(data->FramebufferScale));
    celosia::t_texture texture = nullptr;
    for (int n = 0; n < data->CmdListsCount; n++) {
        const ImDrawList* list = data->CmdLists[n];
        hash = mix(hash, list->VtxBuffer.Data, (size_t)list->VtxBuffer.size_in_bytes());
        hash = mix(hash, list->IdxBuffer.Data, (size_t)list->IdxBuffer.size_in_bytes());
        for (const ImDrawCmd& command : list->CmdBuffer) {
            hash = mix(hash, &command.ClipRect, sizeof(command.ClipRect));
            hash = mix(hash, (uint64_t)(uintptr_t)command.TextureId);
            if (command.TextureId != texture)
                hash = mix(hash, celosia::platform::texture_version(texture = command.TextureId));
            hash = mix(hash, (uint64_t)command.VtxOffset << 32 | command.IdxOffset);
            hash = mix(hash, (uint64_t)command.ElemCount);
            hash = mix(hash, (uint64_t)(uintptr_t)command.UserCallback);
            hash = mix(hash, (uint64_t)(uintptr_t)command.UserCallbackData);
        }
    }
    for (const celosia::effects::t_command& command : celosia::effects::commands) {
        hash = mix(hash, (uint64_t)(uintptr_t)command.shader);
        hash = mix(hash, (uint64_t)command.first);
        for (const celosia::t_texture used : command.textures)
            if (used)
                hash = mix(mix(hash, (uint64_t)(uintptr_t)used), celosia::platform::texture_version(used));
    }
    uint64_t times = 0;
    const auto add = [&](const float* values, size_t count, bool batched) {
        size_t from = 0;
        for (const celosia::effects::t_moving& time : celosia::effects::moving) // in the order they're in there
            if (time.batched == batched) {
                hash = mix(hash, values + from, (time.at - from) * sizeof(float));
                times = mix(times, values + time.at, sizeof(float));
                from = (size_t)time.at + 1;
            }
        hash = mix(hash, values + from, (count - from) * sizeof(float));
    };
    add(celosia::effects::constants.data(), celosia::effects::constants.size(), false);
    add((const float*)celosia::effects::batch.data(), celosia::effects::batch.size() * (sizeof(celosia::effects::t_batched) / sizeof(float)), true);
    return { mix(hash, times), hash };
}

void celosia::ui::animate() { easing = true; }
void celosia::ui::animate_in(float seconds) { change_in_next = ImMin(change_in_next, seconds); }
void celosia::ui::redraw() { must_show = true; same_frames = 0; }

void celosia::ui::follow_title() {
    const auto& [name, accent] = variables::title;
    if (titled.size() == name.size() + accent.size() && titled.starts_with(name) && titled.ends_with(accent))
        return;
    const bool changed = !titled.empty(); // what it starts with goes with the name the window was opened by
    titled.assign(name).append(accent);
    if (changed)
        platform::set_title(titled.c_str());
}

void celosia::ui::show(bool draw) {
    if (cursor != cursor_shown)
        platform::set_cursor(cursor_shown = cursor);
    follow_title();
    const t_look_of look = hash_frame(core::draw_data());
    const bool same = look.all == shown.all && !must_show;
    same_frames = look.still == shown.still && !must_show && !easing && !input::pending() ? same_frames + 1 : 0;
    easing = false;
    must_show = false;
    change_in = change_in_next;
    change_in_next = FLT_MAX;
    shown = look;
    built = std::chrono::steady_clock::now();
    waits = wait_time() > 0.f;
    behind |= !same;
    presented = draw && behind;
    if (presented) {
        behind = false;
        platform::present();
    }
    else
        platform::finish_textures(nullptr);
    platform::free_destroyed_textures();
}

bool celosia::ui::idle() { return same_frames >= settled; }

float celosia::ui::wait_time() {
    const float longest = 3600.f; // what the system's waits can take for sure
    if (display_size.x <= 0.f || display_size.y <= 0.f) // minimized, whatever still moves
        return ImClamp(idle_interval, 0.1f, longest);
    return idle() && !platform::textures_loading() ? ImClamp(ImMin(idle_interval, change_in), 0.001f, longest) : 0.f;
}

float celosia::ui::due_in(float frame_time, bool came) {
    const float since = std::chrono::duration<float>(std::chrono::steady_clock::now() - built).count();
    const float wait = came || input::pending() ? 0.f : wait_time();
    // the mouse moving over nothing sends events far more often than the display shows frames, one that wasn't drawn doesn't wait for it
    return ImMax(ImMax(wait, presented ? 0.f : frame_time) - since, 0.f);
}

float celosia::ui::step_after(float seconds) { // what an animation that starts now steps by, the time spent waiting isn't part of it
    if (!waits)
        return seconds;
    return ImMin(seconds, animations::delta_time > 0.f ? animations::delta_time : 1.f / 60.f);
}

static const celosia::ui::t_kept kept(shown, must_show, easing, change_in, change_in_next, same_frames, presented, behind, waits, built, cursor_shown, titled);
