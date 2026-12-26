#pragma once
#include "../ui/ui.h"
#include "giver.h"
#include <X11/Xutil.h>

// a panel for the window test that only knows the older way to show icons: it has room for a window of whoever asks for it

class t_small_panel : t_own_display {
public:
    static constexpr int side = 24; // of an icon
    std::atomic<Window> icon = None; // the last one, while it's here

    explicit t_small_panel(bool alpha = false) { // it takes in windows that are see-through
        const Window root = DefaultRootWindow(display);
        XVisualInfo kind = {};
        alpha = alpha && XMatchVisualInfo(display, DefaultScreen(display), 32, TrueColor, &kind);
        if (!alpha)
            kind.visual = DefaultVisual(display, DefaultScreen(display)), kind.depth = DefaultDepth(display, DefaultScreen(display));
        XSetWindowAttributes how = {};
        how.override_redirect = True;
        how.background_pixel = alpha ? 0 : 0x0000FF;
        how.colormap = XCreateColormap(display, root, kind.visual, AllocNone);
        window = XCreateWindow(display, root, at, at, side + 6, side + 6, 0, kind.depth, InputOutput, kind.visual, CWOverrideRedirect | CWBackPixel | CWBorderPixel | CWColormap, &how);
        if (alpha)
            XChangeProperty(display, window, atom("_NET_SYSTEM_TRAY_VISUAL"), XA_VISUALID, 32, PropModeReplace, (const unsigned char*)&kind.visualid, 1);
        XMapRaised(display, window);
        XSetSelectionOwner(display, atom("_NET_SYSTEM_TRAY_S0"), window, CurrentTime);
        XEvent here = {};
        here.xclient.type = ClientMessage;
        here.xclient.window = root;
        here.xclient.message_type = atom("MANAGER");
        here.xclient.format = 32;
        here.xclient.data.l[1] = (long)atom("_NET_SYSTEM_TRAY_S0");
        here.xclient.data.l[2] = (long)window;
        XSendEvent(display, root, False, StructureNotifyMask, &here);
        XFlush(display);
        thread = std::thread([this] { listen(); });
    }
    ~t_small_panel() {
        stops = true;
        thread.join();
        if (throws_out && icon)
            XReparentWindow(display, icon, DefaultRootWindow(display), 0, 0);
        XDestroyWindow(display, window);
        XSync(display, False);
    }
    bool throws_out = false; // before it ends. or else what's in it goes with it

    static celosia::t_rect place() { return celosia::t_rect(at + 3.f, at + 3.f, at + 3.f + side, at + 3.f + side); } // of the icon on the screen
    unsigned long middle() { // of the icon, its color with the alpha in front. it isn't what's on the screen where that's put together from all windows
        const t_own_display own;
        XImage* const image = icon ? XGetImage(own.display, icon, side / 2, side / 2, 1, 1, AllPlanes, ZPixmap) : nullptr;
        const unsigned long out = image ? XGetPixel(image, 0, 0) : 0;
        if (image)
            XDestroyImage(image);
        return out;
    }

private:
    static constexpr int at = 20;
    void listen() {
        while (!stops) {
            pollfd connection = { ConnectionNumber(display), POLLIN, 0 };
            poll(&connection, 1, 10);
            while (XPending(display)) {
                XEvent event;
                XNextEvent(display, &event);
                if (event.type == ClientMessage && event.xclient.message_type == atom("_NET_SYSTEM_TRAY_OPCODE") && event.xclient.data.l[1] == 0) {
                    const Window asks = (Window)event.xclient.data.l[2];
                    XSelectInput(display, asks, StructureNotifyMask);
                    XReparentWindow(display, asks, window, 3, 3);
                    XResizeWindow(display, asks, side, side);
                    XMapWindow(display, asks);
                    XSync(display, False);
                    icon = asks;
                }
                else if (event.type == DestroyNotify && event.xdestroywindow.window == icon)
                    icon = None;
            }
        }
    }

    Window window = None;
    std::thread thread;
    std::atomic<bool> stops = false;
};
