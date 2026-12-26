#pragma once

#include "../ui.h"
#include <Windows.h>
#include <windowsx.h>
#include <imm.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <dcomp.h>
#include <dwmapi.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "imm32.lib")
#pragma comment(lib, "uiautomationcore.lib")

namespace celosia_win32 {
	template<class T> void release(T*& object) {
		if (object)
			object->Release();
		object = nullptr;
	}

	std::wstring wide(std::string_view text); // windows' own text is utf-16
	std::string narrow(const wchar_t* text, int length = -1); // -1: up to the zero

	// windows' own kind of icon, whoever gets one destroys it. see icons.cpp
	HICON as_icon(const celosia::platform::t_icon& picture, int size); // null when it's empty
	HICON own_icon(int size); // the .exe's, null when it has none
	celosia::platform::t_icon picture_of(HICON icon); // empty when there's none

	namespace d3d {
		inline ID3D11Device* device;
		inline ID3D11DeviceContext* device_context;

		// the window's that is being worked with
		inline IDXGISwapChain* swapchain;           // off-screen there's none
		inline ID3D11Texture2D* canvas;             // what frames are drawn into, it always has the last one. the window gets what's new in them copied from it
		inline ID3D11RenderTargetView* canvas_view;

		bool create_device(bool compose); // for all windows. compose: their frames go through directcomposition, when there's any
		void destroy_device();
		bool composed(); // they do, and the windows need WS_EX_NOREDIRECTIONBITMAP
		bool create_frames(t_vec2 size); // for a window of that size, which comes after them
		bool show_frames(HWND hwnd);     // in that one
		bool create_canvas(t_vec2 size); // those two do it as well, off-screen it's all there is
		void destroy_frames();
		void resize(t_vec2 size); // when they're another size
		bool ready(float seconds); // see platform::ready()
		void begin_frame(); // plans it, and clears what's going to be drawn again
		celosia::core::changes::t_region copy_frame(); // into the window's image, what's new in it. none: all of it
		void present(const celosia::core::changes::t_region& changed);
		void finish(); // waits until the gpu has drawn everything
		void look_for_loss(); // something failed, or a frame's done off-screen: platform::lose_device() when the device is gone
		void begin_timer(); // around a frame, for platform::frame_stats.gpu_ms
		void end_timer();
		void report_debug_messages(); // debug builds: prints what the d3d11 debug layer reported since the last call
	}

	namespace renderer { // draws the draw lists, for all windows. see renderer_d3d11.cpp
		bool create(); // false when it only got halfway
		void destroy();
		bool draw(const t_draw_data& data); // what core::drawing::plan() made of it, into the canvas. false when there's no memory for it
		void vertices_begin(); // the canvas, its size and the draw lists' vertices are what's drawn with again after a cover
		void cover_begins();   // cover.hlsl's triangle over other images than the canvas comes next, or over it before draw()
		void set_viewport(t_vec2 size);
		bool is_mask(ID3D11ShaderResourceView* view); // it only has an alpha, see platform::create_mask()
		void blend(bool on); // or the shader's output replaces what's there
		ID3D11Buffer* create_constants(size_t size); // null when there's no memory for it
		void* begin_writing(ID3D11Buffer* buffer); // all of it, then Unmap(). null when the device is lost
	}

	namespace effect_renderer { // d3d11 side of celosia::effects, see effects_d3d11.cpp
		bool create(); // what all windows share
		void destroy();
		void update_backdrop(); // before each frame, keeps the window's backdrop the size of the canvas
		void destroy_backdrop();
		void upload_batch(); // before drawing a frame
		void clear(const celosia::core::changes::t_region& parts); // of the image that's drawn into.
	}

	// for that long at most, true once the object (null for none) is signaled. messages: one that comes in ends it too.
	// the timeouts of windows' own functions can be 16 ms late, which is another frame
	bool wait(HANDLE object, float seconds, bool messages);

	namespace ui_automation { // celosia::accessibility for screen readers, see ui_automation.cpp. the first two are about the window being worked with
		LRESULT asked(HWND hwnd, WPARAM w_param, LPARAM l_param); // WM_GETOBJECT, something wants to read the window
		void destroy(HWND hwnd);
		void refresh_preferences(); // platform::preferences()
	}

	namespace window {
		// hidden. its messages are about that state from then on, null is the app's first window. it stays above the owner, when there's one
		HWND create(LPCWSTR title, t_vec2 pos, t_vec2 size, DWORD extended_style, HWND owner, celosia::ui::t_state* state);
		void destroy(HWND hwnd);
		HWND create_hidden(WNDPROC heard); // one that's never seen, for what the system only tells a window. destroyed along with the thread or by DestroyWindow()
		void enable_transparency(HWND hwnd);
		void enable_blur(HWND hwnd, int accent = 4); // 4 is the acrylic blur, 0 turns it off

		// from the window's messages, about the one being worked with
		void resized(t_vec2 size, bool maximized); // the client area
		void hidden(bool now); // it can't be seen, or comes back
		RECT client_area(HWND hwnd, const RECT& window); // of a window there, all of it
		void rescaled(UINT dpi, t_vec2 pos); // it's on a monitor with another scale, windows says where it should go
		void refit(); // the taskbar or the monitor changed, a maximized or full screen window follows
		void to_front(HWND hwnd); // it's in front of the app's others now
		inline LPCTSTR cursor = IDC_ARROW; // over the window
		inline bool layouts = false; // windows has them for the maximize button, since 11
		celosia::ui::t_state* state_of(HWND hwnd); // null for the app's first window
		inline void (*goes)(HWND hwnd) = nullptr;  // it's about to be destroyed. those two are given_win32.cpp's
		inline void (*dropped)(HWND hwnd, HDROP files) = nullptr;

		void show_preview(HWND over, const celosia::platform::t_preview& preview); // over: ours. see preview.cpp
	}
}
