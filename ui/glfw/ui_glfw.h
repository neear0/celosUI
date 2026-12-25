#pragma once

#include "../ui.h"

#include <volk.h> // loads vulkan at runtime, so nothing has to be linked against it
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "../../external/imgui/vulkan/imgui_impl_vulkan.h"

namespace celosia_glfw {
	namespace vulkan {
		inline VkInstance instance = VK_NULL_HANDLE;
		inline VkPhysicalDevice physical_device = VK_NULL_HANDLE;
		inline VkDevice device = VK_NULL_HANDLE;
		inline uint32_t queue_family = (uint32_t)-1;
		inline VkQueue queue = VK_NULL_HANDLE;
		inline VkFormat frame_format = VK_FORMAT_UNDEFINED; // the same for all windows, so they can share the pipelines
		inline VkRenderPass resume_pass = VK_NULL_HANDLE; // like the windows' own, but it goes on with a frame instead of clearing it. the pipelines are made for it and fit both

		struct t_image { // in the gpu's memory, with a view of all its levels
			VkImage image = VK_NULL_HANDLE;
			VkDeviceMemory memory = VK_NULL_HANDLE;
			VkImageView view = VK_NULL_HANDLE;
			bool create(int width, int height, VkFormat format, VkImageUsageFlags usage, uint32_t levels = 1); // false when it only got halfway
			void destroy(); // whatever create() got through
		};

		// the window's that is being worked with
		inline ImGui_ImplVulkanH_Window window_data;
		inline bool swapchain_rebuild = false;
		inline t_image canvas; // every frame is drawn into it. it always has the last one, so only what changed is drawn, and the window's images, which take turns, get what they missed copied from it

		void check_result(VkResult err);
		VkRect2D to_vulkan(const t_rect& rect); // of whole pixels
		VkImageCopy to_copy(const t_rect& rect); // to the same place in the other image
		VkImageMemoryBarrier barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src_access, VkAccessFlags dst_access, uint32_t level = 0, uint32_t level_count = VK_REMAINING_MIP_LEVELS);
		uint32_t memory_type(uint32_t type_bits, VkMemoryPropertyFlags properties); // index of a memory type with those properties, -1 if there's none
		bool create_device(GLFWwindow* window); // instance and device, one that can draw to the window. null when there's none
		void destroy_device();
		bool create_frames(GLFWwindow* window, t_vec2 size); // the window's swapchain and canvas, or only that one with that size off-screen
		bool create_canvas(); // as big as window_data says
		void destroy_frames();
		void resize_swapchain(GLFWwindow* window);
		bool ready(float seconds); // see platform::ready()
		void render(t_draw_data* draw_data);
		void resume(VkCommandBuffer commands); // goes on drawing the frame after its render pass was ended, or begins with one that's only drawn in parts
		void present();

		// what goes to the gpu, for all windows. see queue_vulkan.cpp
		VkCommandBuffer before_frame();          // to record what the next frame needs to be there, whichever window's it is. null when there's no memory for it
		uint64_t send(VkCommandBuffer frame, VkSemaphore image, VkSemaphore drawn, VkFence fence); // a frame, with what was recorded for it. its number, for done()
		void send_uploads();                     // what was recorded, when there's no frame for it to go along with
		void later(std::function<void()> free);  // calls it once the gpu is done with the next frame, up to that one something may be in use
		void done(uint64_t number);              // the gpu is, with the frame of that number and all before it
		void finish();                           // waits for everything, when something is left to be freed or recorded
		void destroy_queue();                    // the device has to be idle
	}

	namespace offscreen { // frames without a window, see offscreen_vulkan.cpp
		bool create(int width, int height); // vulkan::create_frames() calls it
		void next_frame();
		void destroy();
	}

	namespace textures { // images' textures, see textures_vulkan.cpp
		void release_spare(int frames); // the buffers for uploading that weren't used for as many, called for each frame
		void destroy(); // what create_texture() keeps around, the device has to be idle
	}

	namespace x11 { // the compositor blurring the desktop behind the window (kwin), see blur_x11.cpp
		bool blur_supported(GLFWwindow* window);
		void* handle(GLFWwindow* window); // x11's Window, null on another platform
		bool place(GLFWwindow* window, t_rect rect); // moves and resizes it at once, false on another platform
		bool map(GLFWwindow* window); // brings back a minimized one without waiting for it, false on another platform
		void keep_above(GLFWwindow* window, GLFWwindow* other); // the window stays above the other one and goes along with it, before it's shown
		void set_blur(GLFWwindow* window, bool enabled, float rounding); // rounding: the window's corners, the blur stays inside them
		void show_preview(const celosia::platform::t_preview& preview, const t_rect& over); // over: the app's window. see preview_x11.cpp
		bool drag(GLFWwindow* window, int edges, t_vec2 from); // see platform::drag() and drag_x11.cpp
		void took(GLFWwindow* window); // the mouse left the window or it moved, which is the window manager when it was asked
		void mouse_moved();
		void mouse_button(GLFWwindow* window, bool down); // the left one
		// while an edge is pulled it can wait for a frame of the window's new size before it shows either
		void offer_to_wait(GLFWwindow* window); // before the window is shown
		void stop_waiting();
		inline int waited_for = 0; // how many windows' frames are
		void draws();  // the window's next frame begins
		bool drawn();  // that was built, and it's waited for
		void answer(); // it's on the screen
		// input methods, see input_method_x11.cpp
		void follow_input_method();           // before glfwInit()
		void open_input_method();             // reads x11's accents as well, a key that goes down calls it at the latest
		bool asks_about_keys();               // some wait until one said whether it uses them
		void settle_keys(int milliseconds);   // the ones it said it about, and gives it that long for the rest
		void set_text_input(GLFWwindow* window, const t_rect* cursor); // see platform::set_text_input()
		void focus_changed(GLFWwindow* window, bool focused);
		void end_composition();
		void forget_input_method(GLFWwindow* window); // the window is closed, null when the last one was
	}

	namespace effect_renderer { // vulkan side of celosia::effects, see effects_vulkan.cpp
		inline VkCommandBuffer command_buffer = VK_NULL_HANDLE; // the frame being recorded, set by vulkan::render()

		bool create();           // what all windows share, after ImGui_ImplVulkan_Init()
		void destroy();
		VkPipeline drawing_pipeline(); // for all that isn't an effect. null when the device is lost
		bool upload_constants(uint32_t slot, uint32_t slots); // effects::constants for the frame about to be recorded, once the slot's last one is finished
		void create_backdrop();  // sized like the window's swapchain, call again after it's rebuilt. without it the blur draws plain panels
		void destroy_backdrop();
		void destroy_window();   // all the window has
	}
}
