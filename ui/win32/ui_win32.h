#pragma once

#include "../ui.h"
#include <Windows.h>
#include <windowsx.h>
#include <imm.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <dcomp.h>
#include <dwmapi.h>

#include "../../external/imgui/dx11/imgui_impl_dx11.h"

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dcomp.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "imm32.lib")
#pragma comment(lib, "uiautomationcore.lib")

namespace celosia_win32 {
	namespace d3d {
		inline ID3D11Device* device;
		inline ID3D11DeviceContext* device_context;
		inline IDXGISwapChain* swapchain;
		inline ID3D11RenderTargetView* render_target_view;

		bool create_device(ImVec2 size); // for a window of that size, which comes after it
		bool composed(); // its frames go through directcomposition, the window needs WS_EX_NOREDIRECTIONBITMAP then
		bool create_swapchain(HWND hwnd);
		void wait_until_ready(); // before input is read, until the last frame is on its way to the screen. see platform::low_latency
		void present();
		void look_for_loss(); // something failed, or a frame's done off-screen: platform::lose_device() when the device is gone
		bool create_offscreen_device(int width, int height); // drawing into a texture, there's no swapchain
		void resize(ImVec2 size); // the swapchain, when it's another size
		void begin_timer(); // around a frame, for platform::frame_stats.gpu_ms
		void end_timer();
		void destroy_device();
		void report_debug_messages(); // debug builds: prints what the d3d11 debug layer reported since the last call
	}

	namespace effect_renderer { // d3d11 side of celosia::effects, see effects_d3d11.cpp
		bool create();
		void update_backdrop(); // before each frame, keeps the backdrop the size of the back buffer
		void upload_batch(); // before drawing a frame
		void destroy();
	}

	namespace ui_automation { // celosia::accessibility for screen readers, see ui_automation.cpp
		LRESULT asked(HWND hwnd, WPARAM w_param, LPARAM l_param); // WM_GETOBJECT, something wants to read the window
		void refresh_preferences(); // platform::preferences()
		void destroy(HWND hwnd);
	}

	namespace variables {
		inline std::map<std::wstring, std::pair<WNDCLASSEXW, HWND>> windows; // by title, which is also the class name
		inline long default_window_flags = WS_EX_TOPMOST | WS_EX_LAYERED; // WS_EX_TRANSPARENT to be able to click through
	}

	namespace window {
		LRESULT WINAPI wnd_proc(HWND hwnd, UINT msg, WPARAM w_param, LPARAM l_param);
		HWND create(LPCWSTR window_title, ImVec2 pos, ImVec2 size, long window_flags = variables::default_window_flags);
		void enable_transparency(HWND hwnd);
		void enable_blur(HWND hwnd, int accent = 4); // 4 is the acrylic blur, 0 turns it off
		void resized(ImVec2 size, bool maximized); // the client area, from wnd_proc()
		RECT client_area(HWND hwnd, const RECT& window); // of a window there, all of it
		void rescaled(UINT dpi, ImVec2 pos); // it's on a monitor with another scale, windows says where it should go
		void refit(); // the taskbar or the monitor changed, a maximized or full screen window follows
		void show_preview(HWND over, const celosia::platform::t_preview& preview); // over: ours. see preview.cpp
		inline LPCTSTR cursor = IDC_ARROW; // over the window
		inline bool layouts = false; // windows has them for the maximize button, since 11
		void show(HWND hwnd);
		void move(HWND hwnd, ImVec2 pos);
		void destroy();
	}
}