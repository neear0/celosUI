#pragma once

#include "../ui.h"

#include <volk.h> // loads vulkan at runtime, so nothing has to be linked against it
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

namespace celosia_glfw {
	GLFWwindow* current_window(); // the one that's worked with, null off-screen

	namespace vulkan {
		inline VkInstance instance = VK_NULL_HANDLE;
		inline VkPhysicalDevice physical_device = VK_NULL_HANDLE;
		inline VkDevice device = VK_NULL_HANDLE;
		inline uint32_t queue_family = (uint32_t)-1;
		inline VkQueue queue = VK_NULL_HANDLE;
		inline VkFormat frame_format = VK_FORMAT_UNDEFINED; // the same for all windows, so they can share the pipelines

		struct t_has { // what not every driver has
			bool wait = false;    // for a frame to show, VK_KHR_present_wait
			bool regions = false; // telling the system which parts of a frame are new, VK_KHR_incremental_present
			bool release = false; // telling when the system is done with a frame, VK_KHR_swapchain_maintenance1
		};
		inline t_has has;

		struct t_image { // in the gpu's memory, with a view of all its levels
			VkImage image = VK_NULL_HANDLE;
			VkDeviceMemory memory = VK_NULL_HANDLE;
			VkImageView view = VK_NULL_HANDLE;
			bool create(int width, int height, VkFormat format, VkImageUsageFlags usage, uint32_t levels = 1); // one of VK_FORMAT_R8_UNORM is white, with that as its alpha. false when it only got halfway
			void destroy(); // whatever create() got through
		};

		struct t_mapped { // a buffer the cpu writes into or reads from
			VkBuffer buffer = VK_NULL_HANDLE;
			VkDeviceMemory memory = VK_NULL_HANDLE;
			unsigned char* mapped = nullptr; // all the time, mapping it for every frame costs page faults with some drivers. there's nothing to flush
			VkDeviceSize size = 0;
			bool create(VkDeviceSize size, VkBufferUsageFlags usage); // nothing is left of it when it fails
			bool replace(VkDeviceSize size, VkBufferUsageFlags usage); // the gpu has to be done with the one it was
			void destroy();
		};

		// the window's that is being worked with
		struct t_target { // what's drawn for
			VkSurfaceKHR surface = VK_NULL_HANDLE; // null off-screen
			uint32_t width = 0, height = 0; // of its frames
		};
		inline t_target target;
		inline bool swapchain_rebuild = false;
		inline t_image canvas; // every frame is drawn into it. it always has the last one, so only what changed is drawn, and the window's images, which take turns, get what they missed copied from it
		inline bool blank = true; // nothing was drawn into it yet

		void check_result(VkResult err);
		VkRect2D to_vulkan(const t_rect& rect); // of whole pixels
		VkImageCopy to_copy(const t_rect& rect); // to the same place in the other image
		VkImageMemoryBarrier barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src_access, VkAccessFlags dst_access, uint32_t level = 0, uint32_t level_count = VK_REMAINING_MIP_LEVELS);
		uint32_t memory_type(uint32_t type_bits, VkMemoryPropertyFlags properties); // index of a memory type with those properties, -1 if there's none
		bool create_surface(GLFWwindow* window); // target's
		bool create_device(GLFWwindow* window); // instance and device, one that can draw to the window. null when there's none
		void destroy_device();
		bool create_frames(GLFWwindow* window, t_vec2 size); // the window's swapchain and canvas, or only that one with that size off-screen
		void destroy_frames();
		void resize_swapchain(GLFWwindow* window);
		bool ready(float seconds); // see platform::ready()
		void render(t_draw_data* draw_data);
		void resume(VkCommandBuffer commands); // goes on drawing the frame after its render pass was ended, or begins with one that's only drawn in parts
		void present();
		inline constexpr uint32_t frame_count = 2; // on their way at the same time, for each window

		// what goes to the gpu, for all windows. see queue_vulkan.cpp
		VkCommandBuffer before_frame();          // to record what the next frame needs to be there, whichever window's it is. null when there's no memory for it
		uint64_t send(VkCommandBuffer frame, VkSemaphore image, VkSemaphore drawn, VkFence fence); // a frame, with what was recorded for it. its number, for done()
		void send_uploads();                     // what was recorded, when there's no frame for it to go along with
		void later(std::function<void()> free);  // calls it once the gpu is done with the next frame, up to that one something may be in use
		void done(uint64_t number);              // the gpu is, with the frame of that number and all before it
		void finish();                           // waits for everything, when something is left to be freed or recorded
		void destroy_queue();                    // the device has to be idle
	}

	namespace renderer { // draws the draw lists, for all windows. see renderer_vulkan.cpp
		inline VkPipelineLayout layout = VK_NULL_HANDLE; // of all pipelines
		inline VkDescriptorSetLayout texture_layout = VK_NULL_HANDLE, constants_layout = VK_NULL_HANDLE; // of the sets in it
		inline VkSampler sampler = VK_NULL_HANDLE; // all textures are read with it
		// a pipeline fits all of these, they only differ in what happens to what's there
		inline VkRenderPass clear_pass = VK_NULL_HANDLE;
		inline VkRenderPass resume_pass = VK_NULL_HANDLE; // it stays
		inline VkRenderPass cover_pass = VK_NULL_HANDLE;  // it's drawn over anyway

		struct t_geometry { // a frame's
			vulkan::t_mapped vertices, indices;
		};

		bool create_passes(); // once vulkan::frame_format is known
		bool create();        // false when it only got halfway
		void destroy();
		VkResult create_pipeline(VkPipeline* out, const void* pixel_code, size_t size, bool blend = true, bool covers = false); // covers: it draws a triangle over everything instead of the draw lists' vertices
		VkDescriptorSet create_texture_set(VkDescriptorPool pool, VkImageView view); // null when the pool is full
		void set_viewport(VkCommandBuffer commands, uint32_t width, uint32_t height);
		bool draw(const t_draw_data& data, VkCommandBuffer commands, t_geometry& geometry, VkPipeline pipeline, VkDescriptorSet constants); // what core::drawing::plan() made of it. false when there's no memory for it
	}

	namespace textures { // images' textures, see textures_vulkan.cpp
		void release_spare(int frames); // the buffers for uploading that weren't used for as many, called for each frame
		void destroy(); // what create_texture() keeps around, the device has to be idle
	}

	int code_of(int key, int scancode = 0); // glfw's key in celosia::keys and the other way around, -1 when there's no match. see keys_glfw.cpp
	int key_of(int code);

	namespace x11 { // the compositor blurring the desktop behind the window (kwin), see blur_x11.cpp
		bool blur_supported(GLFWwindow* window);
		void* handle(GLFWwindow* window); // the HWND, or x11's Window. null on another platform
		bool find_pointer(t_vec2* pos);   // where the mouse is on the screen, also while there's no window. false when that isn't known
		bool place(GLFWwindow* window, t_rect rect); // moves and resizes it at once, false on another platform
		bool map(GLFWwindow* window); // brings back a minimized one without waiting for it, false on another platform
		void show(GLFWwindow* window);             // glfwShowWindow(), and the desktop knows that the app is there
		void user_asked(const std::string& token); // a click somewhere else, on a notification for example, is for the app. token is what came with it, or nothing
		void activate(GLFWwindow* window);         // it comes to the front for that, window managers don't let an app do that by itself. see front_x11.cpp
		void keep_above(GLFWwindow* window, GLFWwindow* other); // the window stays above the other one and goes along with it, before it's shown
		inline bool (*special)(GLFWwindow* window) = nullptr; // called for each window once it's made, for a part that an app may not have. true when it's one of its own, the desktop isn't blurred behind those. see tray_menu_x11.cpp
		void set_blur(GLFWwindow* window, bool enabled, float rounding); // rounding: the window's corners, the blur stays inside them
		std::vector<t_rect> rows_of(const t_rect& rect, int radius); // one with round corners in ones without, which x11 can take: a row of pixels each where the corners are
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
		// things from other programs, see given_x11.cpp
		bool listen(); // x11's events come by here before glfw has them. false with a glfw that isn't patched
		inline bool (*drag_event)(GLFWwindow* window, const void* event) = nullptr; // true when it was one of those, glfw doesn't get it then
		void refuse_drops(GLFWwindow* window); // nothing in it takes any, glfw says that it does
		// scrolling as far as the fingers go on a touchpad, see scroll_x11.cpp
		void wheel_over(GLFWwindow* window); // the mouse came into the window
		void wheel_left(GLFWwindow* window); // it's gone from there, or the window is
		inline bool (*wheel)(const void* event) = nullptr; // true when it was one of those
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

		bool create();           // what all windows share, after renderer::create()
		void destroy();
		VkPipeline drawing_pipeline(); // for all that isn't an effect. null when the device is lost
		VkDescriptorSet upload_constants(uint32_t slot); // effects::constants for the frame about to be recorded, once the slot's last one is finished. null when there's no memory for them
		void create_backdrop();  // as big as vulkan::target, in place of the one it had, once an effect asked for it. without it the blur draws plain panels
		void destroy_window();   // all the window has, the device has to be idle
	}
}
