#include "../glfw/ui_glfw.h"

// vulkan setup for the glfw windows, based on ImGui's example_glfw_vulkan. they share the device, each has a swapchain and
// frames of its own (listed at the end)

void celosia_glfw::vulkan::check_result(VkResult err) {
    if (err == VK_SUCCESS)
        return;
    if (err == VK_ERROR_DEVICE_LOST || err == VK_ERROR_SURFACE_LOST_KHR) { // both are made again
        celosia::platform::lose_device(err == VK_ERROR_DEVICE_LOST ? "the gpu's driver says so" : "the window can't be drawn to anymore");
        return;
    }
    std::cerr << "[vulkan] error: VkResult = " << err << std::endl;
    if (err < 0)
        abort();
}

uint32_t celosia_glfw::vulkan::memory_type(uint32_t type_bits, VkMemoryPropertyFlags properties) {
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(physical_device, &memory);
    for (uint32_t i = 0; i < memory.memoryTypeCount; i++)
        if ((type_bits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & properties) == properties)
            return i;
    return (uint32_t)-1;
}

VkImageMemoryBarrier celosia_glfw::vulkan::barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src_access, VkAccessFlags dst_access, uint32_t level, uint32_t level_count) {
    VkImageMemoryBarrier b = {};
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.srcAccessMask = src_access;
    b.dstAccessMask = dst_access;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, level, level_count, 0, 1 };
    return b;
}

bool celosia_glfw::vulkan::t_image::create(int width, int height, VkFormat format, VkImageUsageFlags usage, uint32_t levels) {
    VkImageCreateInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = { (uint32_t)width, (uint32_t)height, 1 };
    info.mipLevels = levels;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(device, &info, nullptr, &image) != VK_SUCCESS)
        return false;

    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(device, image, &requirements);
    VkMemoryAllocateInfo allocation = {};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.allocationSize = requirements.size;
    for (const VkMemoryPropertyFlags properties : { (VkMemoryPropertyFlags)VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, (VkMemoryPropertyFlags)0 }) { // any other does when that's full
        allocation.memoryTypeIndex = memory_type(requirements.memoryTypeBits, properties);
        if (allocation.memoryTypeIndex != (uint32_t)-1 && vkAllocateMemory(device, &allocation, nullptr, &memory) == VK_SUCCESS)
            break;
    }
    if (!memory || vkBindImageMemory(device, image, memory, 0) != VK_SUCCESS)
        return false;

    VkImageViewCreateInfo looks = {};
    looks.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    looks.image = image;
    looks.viewType = VK_IMAGE_VIEW_TYPE_2D;
    looks.format = format;
    looks.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1 };
    return vkCreateImageView(device, &looks, nullptr, &view) == VK_SUCCESS;
}

void celosia_glfw::vulkan::t_image::destroy() {
    if (view) vkDestroyImageView(device, view, nullptr);
    if (image) vkDestroyImage(device, image, nullptr);
    if (memory) vkFreeMemory(device, memory, nullptr);
    *this = {};
}

static bool can_wait = false; // for a frame to show, VK_KHR_present_wait
static bool can_tell = false; // the system which parts of a frame are new, VK_KHR_incremental_present

static bool has_extension(const std::vector<VkExtensionProperties>& properties, const char* extension) {
    for (const VkExtensionProperties& p : properties)
        if (strcmp(p.extensionName, extension) == 0)
            return true;
    return false;
}

static bool create_instance(bool windowed) {
    uint32_t glfw_extension_count = 0;
    const char** glfw_extensions = windowed ? glfwGetRequiredInstanceExtensions(&glfw_extension_count) : nullptr;
    if (windowed && !glfw_extensions)
        return false;

    std::vector<const char*> extensions;
    for (uint32_t i = 0; i < glfw_extension_count; i++)
        extensions.push_back(glfw_extensions[i]);

    uint32_t properties_count;
    std::vector<VkExtensionProperties> properties;
    vkEnumerateInstanceExtensionProperties(nullptr, &properties_count, nullptr);
    properties.resize(properties_count);
    celosia_glfw::vulkan::check_result(vkEnumerateInstanceExtensionProperties(nullptr, &properties_count, properties.data()));

    VkInstanceCreateInfo create_info = {};
    create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    if (has_extension(properties, VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME))
        extensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
    if (has_extension(properties, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        create_info.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    create_info.enabledExtensionCount = (uint32_t)extensions.size();
    create_info.ppEnabledExtensionNames = extensions.data();

    if (vkCreateInstance(&create_info, nullptr, &celosia_glfw::vulkan::instance) != VK_SUCCESS)
        return false;
    volkLoadInstance(celosia_glfw::vulkan::instance);
    ImGui_ImplVulkan_LoadFunctions([](const char* name, void*) { return vkGetInstanceProcAddr(celosia_glfw::vulkan::instance, name); }); // the backend has its own function pointers
    return true;
}

static uint32_t draw_queue_family(VkPhysicalDevice gpu, VkSurfaceKHR surface) { // a queue that can draw and present to the window (surface null: only draw), -1 if the gpu has none
    uint32_t count;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
    std::vector<VkQueueFamilyProperties> queues;
    queues.resize(count);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, queues.data());
    for (uint32_t i = 0; i < count; i++) {
        VkBool32 can_present = surface == VK_NULL_HANDLE;
        if (surface)
            vkGetPhysicalDeviceSurfaceSupportKHR(gpu, i, surface, &can_present);
        if ((queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && can_present)
            return i;
    }
    return (uint32_t)-1;
}

// the first gpu that can draw to the window. the system lists the one it wants to be used first (DRI_PRIME=1 changes that), with two of
// them in a laptop that's the one the screen is connected to: the other one takes more power, and every frame has to be copied
static bool select_physical_device(VkSurfaceKHR surface) {
    uint32_t gpu_count = 0;
    vkEnumeratePhysicalDevices(celosia_glfw::vulkan::instance, &gpu_count, nullptr);
    std::vector<VkPhysicalDevice> gpus;
    gpus.resize(gpu_count);
    if (gpu_count == 0 || vkEnumeratePhysicalDevices(celosia_glfw::vulkan::instance, &gpu_count, gpus.data()) < 0)
        return false;

    for (VkPhysicalDevice gpu : gpus) {
        const uint32_t family = draw_queue_family(gpu, surface);
        if (family == (uint32_t)-1) // e.g. a compute card or a gpu without the display attached
            continue;

        VkPhysicalDeviceProperties properties;
        vkGetPhysicalDeviceProperties(gpu, &properties);
        const bool software = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU; // only when there's nothing else
        if (software && celosia_glfw::vulkan::physical_device != VK_NULL_HANDLE)
            continue;
        celosia_glfw::vulkan::physical_device = gpu;
        celosia_glfw::vulkan::queue_family = family;
        if (!software)
            break;
    }
    return celosia_glfw::vulkan::physical_device != VK_NULL_HANDLE;
}

static bool create_logical_device(bool windowed) {
    std::vector<const char*> device_extensions;
    if (windowed)
        device_extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

    uint32_t properties_count;
    std::vector<VkExtensionProperties> properties;
    vkEnumerateDeviceExtensionProperties(celosia_glfw::vulkan::physical_device, nullptr, &properties_count, nullptr);
    properties.resize(properties_count);
    vkEnumerateDeviceExtensionProperties(celosia_glfw::vulkan::physical_device, nullptr, &properties_count, properties.data());
    if (has_extension(properties, "VK_KHR_portability_subset"))
        device_extensions.push_back("VK_KHR_portability_subset");

    const float queue_priority[] = { 1.0f };
    VkDeviceQueueCreateInfo queue_info = {};
    queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_info.queueFamilyIndex = celosia_glfw::vulkan::queue_family;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = queue_priority;

    VkDeviceCreateInfo create_info = {};
    create_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    create_info.queueCreateInfoCount = 1;
    create_info.pQueueCreateInfos = &queue_info;
    VkPhysicalDevicePresentWaitFeaturesKHR present_wait = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR };
    VkPhysicalDevicePresentIdFeaturesKHR present_id = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR, &present_wait };
    can_wait = false;
    if (windowed && celosia::platform::low_latency && vkGetPhysicalDeviceFeatures2KHR && has_extension(properties, VK_KHR_PRESENT_ID_EXTENSION_NAME) && has_extension(properties, VK_KHR_PRESENT_WAIT_EXTENSION_NAME)) {
        VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &present_id };
        vkGetPhysicalDeviceFeatures2KHR(celosia_glfw::vulkan::physical_device, &features);
        can_wait = present_id.presentId && present_wait.presentWait;
    }
    if (can_wait) {
        device_extensions.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
        device_extensions.push_back(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
        create_info.pNext = &present_id;
    }
    can_tell = windowed && has_extension(properties, VK_KHR_INCREMENTAL_PRESENT_EXTENSION_NAME);
    if (can_tell)
        device_extensions.push_back(VK_KHR_INCREMENTAL_PRESENT_EXTENSION_NAME);
    create_info.enabledExtensionCount = (uint32_t)device_extensions.size();
    create_info.ppEnabledExtensionNames = device_extensions.data();
    if (vkCreateDevice(celosia_glfw::vulkan::physical_device, &create_info, nullptr, &celosia_glfw::vulkan::device) != VK_SUCCESS)
        return false;
    volkLoadDevice(celosia_glfw::vulkan::device);
    vkGetDeviceQueue(celosia_glfw::vulkan::device, celosia_glfw::vulkan::queue_family, 0, &celosia_glfw::vulkan::queue);
    return true;
}

static bool create_surface(GLFWwindow* window) {
    using namespace celosia_glfw::vulkan;
    if (window_data.Surface)
        return true;
    if (glfwCreateWindowSurface(instance, window, nullptr, &window_data.Surface) == VK_SUCCESS)
        return true;
    window_data.Surface = VK_NULL_HANDLE;
    std::cerr << "[vulkan] couldn't create a surface for the window" << std::endl;
    return false;
}

bool celosia_glfw::vulkan::create_device(GLFWwindow* window) {
    if (!create_instance(window != nullptr)) {
        std::cerr << "[vulkan] couldn't create an instance" << std::endl;
        return false;
    }
    if (window && !create_surface(window))
        return false;
    if (!select_physical_device(window_data.Surface)) {
        std::cerr << "[vulkan] no gpu can draw to the window" << std::endl;
        return false;
    }
    if (!create_logical_device(window != nullptr)) {
        std::cerr << "[vulkan] couldn't create the device" << std::endl;
        return false;
    }
    return true;
}

void celosia_glfw::vulkan::destroy_device() { // whatever create_device() got through, once the windows' frames are gone
    if (device)
        vkDestroyDevice(device, nullptr);
    if (instance)
        vkDestroyInstance(instance, nullptr);
    frame_format = VK_FORMAT_UNDEFINED;
    device = VK_NULL_HANDLE;
    physical_device = VK_NULL_HANDLE;
    instance = VK_NULL_HANDLE;
}

static constexpr uint32_t min_image_count = 2;
namespace {
    struct t_slot { // see render()
        ImGui_ImplVulkanH_FrameRenderBuffers vertices;
        uint64_t number = 0; // of the last frame in it, see vulkan::send()
    };
}
static std::vector<t_slot> slots;
static bool acquired = false;      // the image the next frame goes into
static uint64_t presented = 0;     // the last frame's number
static std::chrono::steady_clock::time_point presented_at;
static bool shown = true;          // it's on screen, or there's no telling
static bool frame_pending = false; // render() submitted a frame that present() still has to show
static std::vector<celosia::core::changes::t_region> missed; // for each of the window's images: what changed since it got the last frame
static VkFramebuffer framebuffer = VK_NULL_HANDLE; // the canvas'
static bool blank = true;          // nothing was drawn into it yet

bool celosia_glfw::vulkan::create_canvas() {
    const ImGui_ImplVulkanH_Window& wd = window_data;
    blank = true;
    if (!canvas.create(wd.Width, wd.Height, wd.SurfaceFormat.format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT))
        return false;
    VkFramebufferCreateInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
    info.renderPass = wd.RenderPass;
    info.attachmentCount = 1;
    info.pAttachments = &canvas.view;
    info.width = (uint32_t)wd.Width;
    info.height = (uint32_t)wd.Height;
    info.layers = 1;
    return vkCreateFramebuffer(device, &info, nullptr, &framebuffer) == VK_SUCCESS;
}

static void destroy_canvas() { // the device has to be idle
    if (framebuffer)
        vkDestroyFramebuffer(celosia_glfw::vulkan::device, framebuffer, nullptr);
    framebuffer = VK_NULL_HANDLE;
    celosia_glfw::vulkan::canvas.destroy();
}

static bool make_swapchain(GLFWwindow* window) { // as big as the window is now, in place of the one it had
    using namespace celosia_glfw::vulkan;
    int width, height;
    glfwGetFramebufferSize(window, &width, &height);
    if (width <= 0 || height <= 0) // minimized, it's done later
        return false;
    ImGui_ImplVulkanH_CreateOrResizeWindow(instance, physical_device, device, &window_data, queue_family, nullptr, width, height, min_image_count);
    if (celosia::platform::device_lost)
        return false;
    window_data.FrameIndex = 0;
    window_data.SemaphoreIndex = 0;
    acquired = false; // along with its semaphore
    shown = true;
    missed.clear();
    destroy_canvas(); // the device is idle after that
    if (create_canvas())
        return true;
    std::cerr << "[vulkan] there's no memory for the window's frames" << std::endl;
    destroy_canvas();
    return false;
}

bool celosia_glfw::vulkan::create_frames(GLFWwindow* window, t_vec2 size) {
    if (!window)
        return offscreen::create((int)size.x, (int)size.y);
    if (!create_surface(window))
        return false;
    VkBool32 can_present = false;
    vkGetPhysicalDeviceSurfaceSupportKHR(physical_device, queue_family, window_data.Surface, &can_present);
    if (!can_present) {
        std::cerr << "[vulkan] the gpu the other windows are drawn with can't draw to this one" << std::endl;
        return false;
    }
    VkSurfaceCapabilitiesKHR capabilities = {};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device, window_data.Surface, &capabilities);
    if (!(capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) { // it doesn't have to, but they all do
        std::cerr << "[vulkan] the gpu can't copy to the window" << std::endl;
        return false;
    }
    const VkFormat formats[] = { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8_UNORM, VK_FORMAT_R8G8B8_UNORM };
    const bool is_first = frame_format == VK_FORMAT_UNDEFINED;
    window_data.SurfaceFormat = ImGui_ImplVulkanH_SelectSurfaceFormat(physical_device, window_data.Surface, is_first ? formats : &frame_format, is_first ? count(formats) : 1, VK_COLORSPACE_SRGB_NONLINEAR_KHR);
    if (is_first)
        frame_format = window_data.SurfaceFormat.format;
    if (window_data.SurfaceFormat.format != frame_format) {
        std::cerr << "[vulkan] the window can't have the format the others have" << std::endl;
        return false;
    }
    VkPresentModeKHR present_modes[] = { VK_PRESENT_MODE_FIFO_KHR }; // vsync, same as the d3d11 swapchain
    window_data.PresentMode = ImGui_ImplVulkanH_SelectPresentMode(physical_device, window_data.Surface, present_modes, count(present_modes));
    window_data.ClearValue = {}; // fully transparent, like the d3d11 clear
    swapchain_rebuild = !make_swapchain(window);
    return !celosia::platform::device_lost;
}

void celosia_glfw::vulkan::resize_swapchain(GLFWwindow* window) {
    if (!make_swapchain(window))
        return;
    swapchain_rebuild = false;
    effect_renderer::destroy_backdrop(); // the device is idle after the rebuild
    effect_renderer::create_backdrop();
}

static void rebuild_later() { // before the next frame, this one may not have been shown
    celosia_glfw::vulkan::swapchain_rebuild = true;
    celosia::ui::redraw();
}

VkRect2D celosia_glfw::vulkan::to_vulkan(const t_rect& rect) {
    return { { (int32_t)rect.Min.x, (int32_t)rect.Min.y }, { (uint32_t)rect.GetWidth(), (uint32_t)rect.GetHeight() } };
}

VkImageCopy celosia_glfw::vulkan::to_copy(const t_rect& rect) {
    const VkImageSubresourceLayers level = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    const VkOffset3D at = { (int32_t)rect.Min.x, (int32_t)rect.Min.y, 0 };
    return { level, at, level, at, { (uint32_t)rect.GetWidth(), (uint32_t)rect.GetHeight(), 1 } };
}

static VkQueryPool timestamps = VK_NULL_HANDLE; // where a frame starts and ends on the gpu, two per slot. only made once platform::measure_gpu is on
static uint32_t timestamp_slots = 0;
static uint32_t timestamps_written = 0; // a bit per slot

static void destroy_timestamps() {
    if (timestamps)
        vkDestroyQueryPool(celosia_glfw::vulkan::device, timestamps, nullptr);
    timestamps = VK_NULL_HANDLE;
    timestamps_written = 0;
}

static void read_timestamps(uint32_t slot) { // of the frame that used the slot last, it's finished
    uint64_t times[2];
    if (!(timestamps_written & (1u << slot)) || vkGetQueryPoolResults(celosia_glfw::vulkan::device, timestamps, slot * 2, 2, sizeof(times), times, sizeof(times[0]), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
        return;
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(celosia_glfw::vulkan::physical_device, &properties);
    celosia::platform::frame_stats.gpu_ms = (float)((double)(times[1] - times[0]) * properties.limits.timestampPeriod / 1e6);
}

static bool begin_timestamps(VkCommandBuffer commands, uint32_t slot, uint32_t slots) {
    if (timestamps && timestamp_slots != slots) // the swapchain was rebuilt with another number of images, the device was idle then
        destroy_timestamps();
    if (!timestamps) {
        VkQueryPoolCreateInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        info.queryType = VK_QUERY_TYPE_TIMESTAMP;
        info.queryCount = slots * 2;
        if (vkCreateQueryPool(celosia_glfw::vulkan::device, &info, nullptr, &timestamps) != VK_SUCCESS)
            return false;
        timestamp_slots = slots;
    }
    vkCmdResetQueryPool(commands, timestamps, slot * 2, 2);
    vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timestamps, slot * 2);
    timestamps_written |= 1u << slot;
    return true;
}

static bool acquire(uint64_t timeout) { // waits for the slot and an image to draw into, false when there's none in time or the swapchain has to be rebuilt first
    using namespace celosia_glfw::vulkan;
    if (acquired)
        return true;
    ImGui_ImplVulkanH_Window* wd = &window_data;
    if (!framebuffer) // it was minimized when it was opened, or when the device was lost
        return false;
    if (const VkResult err = vkWaitForFences(device, 1, &wd->Frames[wd->SemaphoreIndex].Fence, VK_TRUE, timeout); err == VK_TIMEOUT)
        return false;
    else
        check_result(err);
    if (celosia::platform::device_lost)
        return false;
    if (wd->SemaphoreIndex < slots.size())
        done(slots[wd->SemaphoreIndex].number);
    celosia_glfw::textures::release_spare(30);
    if (!wd->Surface) {
        wd->FrameIndex = wd->SemaphoreIndex;
        return acquired = true;
    }
    const VkResult err = vkAcquireNextImageKHR(device, wd->Swapchain, timeout, wd->FrameSemaphores[wd->SemaphoreIndex].ImageAcquiredSemaphore, VK_NULL_HANDLE, &wd->FrameIndex);
    if (err == VK_TIMEOUT || err == VK_NOT_READY)
        return false;
    if (err == VK_ERROR_OUT_OF_DATE_KHR) { // no image, nothing was signaled
        rebuild_later();
        return false;
    }
    if (err == VK_SUBOPTIMAL_KHR) // an image was still acquired, draw and present it and rebuild afterwards
        rebuild_later();
    else
        check_result(err);
    return acquired = !celosia::platform::device_lost;
}

static constexpr float longest = 0.1f; // seconds to wait for a window, one that's covered may never show its frames and never have an image

bool celosia_glfw::vulkan::ready(float seconds) {
    if (!celosia::platform::low_latency || !window_data.Swapchain || swapchain_rebuild || celosia::platform::device_lost)
        return true;
    const float left = longest - std::chrono::duration<float>(std::chrono::steady_clock::now() - presented_at).count();
    const uint64_t timeout = (uint64_t)(clamp(seconds, 0.f, larger(left, 0.f)) * 1e9f);
    if (can_wait && !shown)
        shown = vkWaitForPresentKHR(device, window_data.Swapchain, presented, timeout) != VK_TIMEOUT;
    else
        shown = true;
    if (shown && acquire(timeout)) // the image is there once it's shown, without the extension this is what waits
        return true;
    return left <= 0.f || swapchain_rebuild || celosia::platform::device_lost;
}

void celosia_glfw::vulkan::resume(VkCommandBuffer commands) {
    const celosia::core::changes::t_region& region = celosia::core::drawing::region;
    const t_rect area = region.whole ? t_rect(0.f, 0.f, (float)window_data.Width, (float)window_data.Height) : region.bounds();
    VkRenderPassBeginInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    info.renderPass = resume_pass;
    info.framebuffer = framebuffer;
    info.renderArea = to_vulkan(area);
    vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
}

static void begin_drawing(VkCommandBuffer commands) { // into the canvas, see drawing::plan(). it rests in the layout for copying from it
    using namespace celosia_glfw::vulkan;
    const bool whole = celosia::core::drawing::region.whole;
    const VkImageMemoryBarrier draw_into = barrier(canvas.image, whole ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        0, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr, 1, &draw_into); // the last frame may still be copied from it
    if (whole) {
        VkRenderPassBeginInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        info.renderPass = window_data.RenderPass;
        info.framebuffer = framebuffer;
        info.renderArea.extent = { (uint32_t)window_data.Width, (uint32_t)window_data.Height };
        info.clearValueCount = 1;
        info.pClearValues = &window_data.ClearValue;
        vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
        return;
    }
    resume(commands);
    const celosia::core::changes::t_region& to_clear = celosia::core::drawing::to_clear;
    if (to_clear.empty())
        return;
    const VkClearAttachment clear = { VK_IMAGE_ASPECT_COLOR_BIT, 0, window_data.ClearValue };
    VkClearRect rects[celosia::core::changes::t_region::most];
    for (int i = 0; i < to_clear.count; i++)
        rects[i] = { to_vulkan(to_clear.rects[i]), 0, 1 };
    vkCmdClearAttachments(commands, 1, &clear, (uint32_t)to_clear.count, rects);
}

static void end_drawing(VkCommandBuffer commands) {
    using namespace celosia_glfw::vulkan;
    vkCmdEndRenderPass(commands);
    const VkImageMemoryBarrier copy_from = barrier(canvas.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &copy_from);
}

static void copy_to_window(VkCommandBuffer commands) { // what its image missed. the frame waits for the image here
    using namespace celosia_glfw::vulkan;
    celosia::core::changes::t_region& parts = missed[window_data.FrameIndex];
    const t_rect all(0.f, 0.f, (float)window_data.Width, (float)window_data.Height);
    VkImageCopy copies[celosia::core::changes::t_region::most];
    uint32_t count = 0;
    const bool whole = parts.whole;
    parts.clip(all); // while the window is resized the image can be ahead of its events
    if (whole)
        copies[count++] = to_copy(all);
    for (int i = 0; i < parts.count && !whole; i++)
        copies[count++] = to_copy(parts.rects[i]);
    parts.clear();
    if (count == 0) // it has this frame
        return;
    const VkImage image = window_data.Frames[window_data.FrameIndex].Backbuffer;
    const VkImageMemoryBarrier before = barrier(image, whole ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &before);
    vkCmdCopyImage(commands, canvas.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, count, copies);
    const VkImageMemoryBarrier after = barrier(image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0);
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &after);
}

// frames in flight cycle through slots (wd->SemaphoreIndex), each with its own command buffer, vertices, fence and acquire
// semaphore, and the slot's fence is waited on before any of them is reused. the render complete semaphore belongs to the swapchain
// image (wd->FrameIndex), since presenting that image is what waits on it
void celosia_glfw::vulkan::render(t_draw_data* draw_data) {
    ImGui_ImplVulkanH_Window* wd = &window_data;
    if (!acquire(wd->Surface ? (uint64_t)(longest * 1e9f) : UINT64_MAX)) {
        celosia::ui::redraw(); // the next one tries again
        return;
    }
    acquired = false;
    ImGui_ImplVulkanH_Frame* fd = &wd->Frames[wd->SemaphoreIndex];

    celosia::platform::frame_stats.copied_pixels = 0;
    if (celosia::platform::measure_gpu)
        read_timestamps(wd->SemaphoreIndex);

    check_result(vkResetFences(device, 1, &fd->Fence));
    check_result(vkResetCommandPool(device, fd->CommandPool, 0));
    VkCommandBufferBeginInfo begin_info = {};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags |= VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check_result(vkBeginCommandBuffer(fd->CommandBuffer, &begin_info));
    effect_renderer::command_buffer = fd->CommandBuffer;
    const bool constants_there = effect_renderer::upload_constants(wd->SemaphoreIndex, wd->ImageCount); // not when it's out of memory, the frame stays empty
    const bool timed = celosia::platform::measure_gpu && begin_timestamps(fd->CommandBuffer, wd->SemaphoreIndex, wd->ImageCount);

    const bool windowed = wd->Surface != VK_NULL_HANDLE;
    celosia::core::changes::t_region changed = celosia::core::changes::to_draw();
    if (windowed && missed.size() != wd->ImageCount)
        missed.assign(wd->ImageCount, { .whole = true });
    for (celosia::core::changes::t_region& image : missed)
        image.add(changed);
    changed.whole |= blank;
    celosia::core::drawing::plan(draw_data, changed, t_vec2((float)wd->Width, (float)wd->Height)); // while the window is resized the canvas can be ahead of its events

    if (slots.size() < wd->ImageCount)
        slots.resize(wd->ImageCount);
    t_slot& slot = slots[wd->SemaphoreIndex];
    if (!celosia::core::drawing::region.empty()) { // it's not the same frame once more
        begin_drawing(fd->CommandBuffer);
        const VkPipeline pipeline = effect_renderer::drawing_pipeline();
        blank = !pipeline || !constants_there;
        if (!blank)
            ImGui_ImplVulkan_RenderDrawData(draw_data, fd->CommandBuffer, &slot.vertices, pipeline);
        else {
            celosia::core::changes::lost.clear();
            celosia::ui::redraw();
        }
        end_drawing(fd->CommandBuffer);
    }
    if (windowed)
        copy_to_window(fd->CommandBuffer);
    if (timed)
        vkCmdWriteTimestamp(fd->CommandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamps, wd->SemaphoreIndex * 2 + 1);
    check_result(vkEndCommandBuffer(fd->CommandBuffer));

    slot.number = send(fd->CommandBuffer, windowed ? wd->FrameSemaphores[wd->SemaphoreIndex].ImageAcquiredSemaphore : VK_NULL_HANDLE,
        windowed ? wd->FrameSemaphores[wd->FrameIndex].RenderCompleteSemaphore : VK_NULL_HANDLE, fd->Fence); // off-screen nothing else touches the images
    frame_pending = !celosia::platform::device_lost;
}

void celosia_glfw::vulkan::present() {
    if (!frame_pending)
        return;
    frame_pending = false;
    ImGui_ImplVulkanH_Window* wd = &window_data;
    if (!wd->Surface) {
        offscreen::next_frame();
        return;
    }
    VkSemaphore render_complete = wd->FrameSemaphores[wd->FrameIndex].RenderCompleteSemaphore;

    VkPresentInfoKHR info = {};
    info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &render_complete;
    info.swapchainCount = 1;
    info.pSwapchains = &wd->Swapchain;
    info.pImageIndices = &wd->FrameIndex;
    VkPresentIdKHR id = { VK_STRUCTURE_TYPE_PRESENT_ID_KHR, nullptr, 1, &presented };
    presented++;
    if (can_wait)
        info.pNext = &id;
    VkRectLayerKHR parts[celosia::core::changes::t_region::most];
    VkPresentRegionKHR part = { 0, parts };
    const VkPresentRegionsKHR new_parts = { VK_STRUCTURE_TYPE_PRESENT_REGIONS_KHR, info.pNext, 1, &part };
    celosia::core::changes::t_region changed = celosia::core::changes::to_draw(); // since the last one that was presented, the image may have been older
    changed.clip(t_rect(0.f, 0.f, (float)wd->Width, (float)wd->Height));
    if (can_tell && !changed.whole && !changed.empty()) {
        for (int i = 0; i < changed.count; i++) {
            const VkRect2D rect = to_vulkan(changed.rects[i]);
            parts[part.rectangleCount++] = { rect.offset, rect.extent, 0 };
        }
        info.pNext = &new_parts;
    }
    VkResult err = vkQueuePresentKHR(queue, &info);
    presented_at = std::chrono::steady_clock::now();
    wd->SemaphoreIndex = (wd->SemaphoreIndex + 1) % wd->ImageCount; // the slot was used either way
    if (err == VK_ERROR_OUT_OF_DATE_KHR || err == VK_SUBOPTIMAL_KHR) {
        rebuild_later();
        return;
    }
    check_result(err);
    shown = false;
}

void celosia_glfw::vulkan::destroy_frames() { // whatever create_frames() got through
    if (device) {
        vkDeviceWaitIdle(device);
        destroy_canvas();
        effect_renderer::destroy_window();
        destroy_timestamps();
        for (t_slot& slot : slots)
            ImGui_ImplVulkanH_DestroyFrameRenderBuffers(device, &slot.vertices, nullptr);
        if (window_data.Surface)
            ImGui_ImplVulkanH_DestroyWindow(instance, device, &window_data, nullptr); // the surface along with the swapchain
        else
            offscreen::destroy();
    }
    else if (window_data.Surface)
        vkDestroySurfaceKHR(instance, window_data.Surface, nullptr);
    window_data = ImGui_ImplVulkanH_Window();
    slots.clear();
    missed.clear();
    acquired = false;
    shown = true;
    frame_pending = false;
    swapchain_rebuild = false;
    presented = 0;
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, celosia_glfw::vulkan::window_data, celosia_glfw::vulkan::swapchain_rebuild, celosia_glfw::vulkan::canvas, framebuffer, blank, slots, missed, acquired, presented, presented_at, shown, frame_pending, timestamps, timestamp_slots, timestamps_written);
