# run by FetchContent in glfw's source directory after it's downloaded, and again whenever this file changed (PATCH_COMMAND in CMakeLists.txt)

macro(open name) # as it was downloaded, an older version of this patch may have changed it since
    set(file ${name})
    if(NOT EXISTS ${file}.downloaded)
        file(COPY_FILE ${file} ${file}.downloaded)
    endif()
    file(READ ${file}.downloaded source)
endmacro()

function(put_before anchor patch) # in that file. what's there already stays, the first versions of this patch kept no copy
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

open(src/x11_window.c)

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

# window managers send windows more than glfw knows of, see ui/glfw/drag_x11.cpp, and touchpads tell more than it asks for, see ui/glfw/scroll_x11.cpp
string(REPLACE "void (*celosui_x11_event)(GLFWwindow* window, const XEvent* event) = NULL; // celosui: sees a window's events first\n\n" "" source "${source}") # an older version's, from when it kept no copy
string(REPLACE "    if (celosui_x11_event) // celosui\n        celosui_x11_event((GLFWwindow*) window, event);\n\n" "" source "${source}")
put_before("// Process the specified X event
//
static void processEvent(XEvent *event)" "int (*celosui_x11_event)(GLFWwindow* window, const XEvent* event) = NULL; // celosui: sees a window's events first, true when glfw has nothing to do with it

")
put_before("    switch (event->type)
    {
        case ReparentNotify:" "    if (celosui_x11_event && celosui_x11_event((GLFWwindow*) window, event)) // celosui
        return;

")
put_before("    if (event->type == GenericEvent)
    {
        if (_glfw.x11.xi.available)" "    if (event->type == GenericEvent && celosui_x11_event && celosui_x11_event(NULL, event)) // celosui: a touchpad's, for no window
        return;

")

# glfw gives input methods (chinese, japanese, korean) no way to show what they're putting together in the window, and reports the
# keys they used as well, see ui/glfw/input_method_x11.cpp
put_before("// Process the specified X event
//
static void processEvent(XEvent *event)" "static void processEvent(XEvent *event);
int (*celosui_x11_key)(GLFWwindow* window, XEvent* event, int* filtered) = NULL; // celosui: sees keys before the input method, true when it has the key
void celosui_x11_process(XEvent* event) { processEvent(event); }
XIC (*celosui_x11_create_ic)(GLFWwindow* window, XIM method, XIMCallback* destroyed) = NULL; // celosui: null for glfw's own
XIC celosui_x11_ic(GLFWwindow* window) { return ((_GLFWwindow*) window)->x11.ic; }

")
put_before("    filtered = XFilterEvent(event, None);
" "    if ((event->type == KeyPress || event->type == KeyRelease) && celosui_x11_key) // celosui
    {
        _GLFWwindow* pressed_in = NULL;
        XFindContext(_glfw.x11.display, event->xany.window, _glfw.x11.context, (XPointer*) &pressed_in);
        if (celosui_x11_key((GLFWwindow*) pressed_in, event, &filtered))
            return;
    }
    else
")
put_before("    window->x11.ic = XCreateIC(_glfw.x11.im," "    if (celosui_x11_create_ic) // celosui
        window->x11.ic = celosui_x11_create_ic((GLFWwindow*) window, _glfw.x11.im, &callback);
    if (!window->x11.ic)
")

file(WRITE ${file} "${source}")

# starting glfw reads all of x11's accents and looks for an input method, which is a good part of the time an app takes to start
open(src/x11_init.c)
put_before("int _glfwInitX11(void)" "int celosui_x11_input_method_later = 0; // celosui: glfwInit() leaves it to this
void celosui_x11_open_input_method(const char* modifiers)
{
    if (_glfw.x11.im || !XSupportsLocale() || !_glfw.x11.xlib.utf8)
        return;
    XSetLocaleModifiers(modifiers);
    XRegisterIMInstantiateCallback(_glfw.x11.display, NULL, NULL, NULL, inputMethodInstantiateCallback, NULL);
}

")
put_before("    if (XSupportsLocale() && _glfw.x11.xlib.utf8)
    {
        XSetLocaleModifiers(\"\");" "    if (!celosui_x11_input_method_later) // celosui
")
file(WRITE ${file} "${source}")
