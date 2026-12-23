#include "ui/ui.h"

// celosia::platform without a window or a gpu, so the ui core can be driven by checks.cpp alone

static int textures = 0;

namespace celosia::platform {
    void new_frame() { // what the renderers do on their first frame
        ImFontAtlas* atlas = ImGui::GetIO().Fonts;
        if (!atlas->IsBuilt()) {
            unsigned char* pixels;
            int width, height;
            atlas->GetTexDataAsRGBA32(&pixels, &width, &height);
        }
    }
    void present() {}
    ImVec2 display_size() { return ui::size; }
    ImVec2 framebuffer_scale() { return ImVec2(1.f, 1.f); }

    bool key_held(int) { return false; }
    ImVec2 cursor_pos() { return ImVec2(-1.f, -1.f); }
    ImRect window_rect() { return ImRect(ImVec2(0.f, 0.f), ui::size); }
    ImVec2 screen_size() { return ImVec2(1920.f, 1080.f); }
    void move(ImVec2) {}
    void bring_to_top() {}

    bool blur_supported() { return false; }
    void set_blur(bool) {}

    ImTextureID create_texture(const unsigned char*, int, int) { return (ImTextureID)(intptr_t)++textures; }
    void destroy_texture(ImTextureID) {}
    void draw_effect(const ImDrawList*, const ImDrawCmd*) {}
    ImTextureID backdrop_texture() { return (ImTextureID)(intptr_t)-1; }
}
