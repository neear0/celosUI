# run by FetchContent in glfw's source directory after it's downloaded (PATCH_COMMAND in CMakeLists.txt)
set(file src/x11_window.c)
file(READ ${file} source)

function(put_before anchor patch) # what's there already stays as it is
    string(REPLACE "\r" "" anchor "${anchor}") # this file may be checked out with windows line endings, glfw's sources aren't
    string(REPLACE "\r" "" patch "${patch}")
    string(FIND "${source}" "${patch}" patched)
    if(patched GREATER -1)
        return()
    endif()
    string(FIND "${source}" "${anchor}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "glfw_patch/patch.cmake: ${file} doesn't look like glfw 3.4's anymore, update the patch")
    endif()
    string(REPLACE "${anchor}" "${patch}${anchor}" source "${source}")
    set(source "${source}" PARENT_SCOPE)
endfunction()

# glfw 3.4 gives windows without an opengl context (vulkan) the default x11 visual, which has no alpha channel, so a
# transparent framebuffer stays opaque on x11. this makes it pick a 32 bit visual with alpha for them, the way it does for glx
put_before("    if (!visual)
    {
        visual = DefaultVisual(_glfw.x11.display, _glfw.x11.screen);" "    if (!visual && fbconfig->transparent) // celosui: a visual with alpha for vulkan windows too
    {
        XVisualInfo wanted = {0};
        wanted.screen = _glfw.x11.screen;
        wanted.depth = 32;
        wanted.class = TrueColor;
        int count = 0;
        XVisualInfo* infos = XGetVisualInfo(_glfw.x11.display, VisualScreenMask | VisualDepthMask | VisualClassMask, &wanted, &count);
        for (int i = 0; i < count; i++)
        {
            if (_glfwIsVisualTransparentX11(infos[i].visual))
            {
                visual = infos[i].visual;
                depth = infos[i].depth;
                break;
            }
        }
        if (infos)
            XFree(infos);
    }

")

# window managers send windows more than glfw knows of, see ui/glfw/drag_x11.cpp
put_before("// Process the specified X event
//
static void processEvent(XEvent *event)" "void (*celosui_x11_event)(GLFWwindow* window, const XEvent* event) = NULL; // celosui: sees a window's events first

")
put_before("    switch (event->type)
    {
        case ReparentNotify:" "    if (celosui_x11_event) // celosui
        celosui_x11_event((GLFWwindow*) window, event);

")

file(WRITE ${file} "${source}")
