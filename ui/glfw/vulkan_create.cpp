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

static bool can_wait = false; // for a frame to show, VK_KHR_present_wait
static bool can_tell = false; // the system which parts of a frame are new, VK_KHR_incremental_present

static bool has_extension(const ImVector<VkExtensionProperties>& properties, const char* extension) {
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

    ImVector<const char*> extensions;
    for (uint32_t i = 0; i < glfw_extension_count; i++)
        extensions.push_back(glfw_extensions[i]);

    uint32_t properties_count;
    ImVector<VkExtensionProperties> properties;
    vkEnumerateInstanceExtensionProperties(nullptr, &properties_count, nullptr);
    properties.resize(properties_count);
    celosia_glfw::vulkan::check_result(vkEnumerateInstanceExtensionProperties(nullptr, &properties_count, properties.Data));

    VkInstanceCreateInfo create_info = {};
    create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    if (has_extension(properties, VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME))
        extensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
    if (has_extension(properties, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        create_info.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    create_info.enabledExtensionCount = (uint32_t)extensions.Size;
    create_info.ppEnabledExtensionNames = extensions.Data;

    if (vkCreateInstance(&create_info, nullptr, &celosia_glfw::vulkan::instance) != VK_SUCCESS)
        return false;
    volkLoadInstance(celosia_glfw::vulkan::instance);
    ImGui_ImplVulkan_LoadFunctions([](const char* name, void*) { return vkGetInstanceProcAddr(celosia_glfw::vulkan::instance, name); }); // the backend has its own function pointers
    return true;
}

static uint32_t draw_queue_family(VkPhysicalDevice gpu, VkSurfaceKHR surface) { // a queue that can draw and present to the window (surface null: only draw), -1 if the gpu has none
    uint32_t count;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
    ImVector<VkQueueFamilyProperties> queues;
    queues.resize(count);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, queues.Data);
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
    ImVector<VkPhysicalDevice> gpus;
    gpus.resize(gpu_count);
    if (gpu_count == 0 || vkEnumeratePhysicalDevices(celosia_glfw::vulkan::instance, &gpu_count, gpus.Data) < 0)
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
    ImVector<const char*> device_extensions;
    if (windowed)
        device_extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

    uint32_t properties_count;
    ImVector<VkExtensionProperties> properties;
    vkEnumerateDeviceExtensionProperties(celosia_glfw::vulkan::physical_device, nullptr, &properties_count, nullptr);
    properties.resize(properties_count);
    vkEnumerateDeviceExtensionProperties(celosia_glfw::vulkan::physical_device, nullptr, &properties_count, properties.Data);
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
    create_info.enabledExtensionCount = (uint32_t)device_extensions.Size;
    create_info.ppEnabledExtensionNames = device_extensions.Data;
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
static std::vector<celosia::core::changes::t_region> stale; // for each image: what changed since it was drawn into, it still has that frame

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
    stale.clear();
    return true;
}

bool celosia_glfw::vulkan::create_frames(GLFWwindow* window, ImVec2 size) {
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
    const VkFormat formats[] = { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8_UNORM, VK_FORMAT_R8G8B8_UNORM };
    const bool is_first = frame_format == VK_FORMAT_UNDEFINED;
    window_data.SurfaceFormat = ImGui_ImplVulkanH_SelectSurfaceFormat(physical_device, window_data.Surface, is_first ? formats : &frame_format, is_first ? IM_ARRAYSIZE(formats) : 1, VK_COLORSPACE_SRGB_NONLINEAR_KHR);
    if (is_first)
        frame_format = window_data.SurfaceFormat.format;
    if (window_data.SurfaceFormat.format != frame_format) {
        std::cerr << "[vulkan] the window can't have the format the others have" << std::endl;
        return false;
    }
    VkPresentModeKHR present_modes[] = { VK_PRESENT_MODE_FIFO_KHR }; // vsync, same as the d3d11 swapchain
    window_data.PresentMode = ImGui_ImplVulkanH_SelectPresentMode(physical_device, window_data.Surface, present_modes, IM_ARRAYSIZE(present_modes));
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

VkRect2D celosia_glfw::vulkan::to_vulkan(const ImRect& rect) {
    return { { (int32_t)rect.Min.x, (int32_t)rect.Min.y }, { (uint32_t)rect.GetWidth(), (uint32_t)rect.GetHeight() } };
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
    if (!wd->Frames) // it was minimized when it was opened, or when the device was lost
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
    const uint64_t timeout = (uint64_t)(ImClamp(seconds, 0.f, ImMax(left, 0.f)) * 1e9f);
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
    const ImRect area = region.whole ? ImRect(0.f, 0.f, (float)window_data.Width, (float)window_data.Height) : region.bounds();
    VkRenderPassBeginInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    info.renderPass = resume_pass;
    info.framebuffer = window_data.Frames[window_data.FrameIndex].Framebuffer;
    info.renderArea = to_vulkan(area);
    vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
}

// an image rests in the layout for the screen, or for capture() to copy
static void move_image(VkCommandBuffer commands, bool to_draw) {
    const ImGui_ImplVulkanH_Window& wd = celosia_glfw::vulkan::window_data;
    const bool windowed = wd.Surface != VK_NULL_HANDLE;
    const VkImageLayout rests = windowed ? VK_IMAGE_LAYOUT_PRESENT_SRC_KHR : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    VkImageMemoryBarrier barrier = {};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcAccessMask = to_draw ? 0 : VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = to_draw ? VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT : windowed ? 0 : VK_ACCESS_TRANSFER_READ_BIT;
    barrier.oldLayout = to_draw ? rests : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    barrier.newLayout = to_draw ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : rests;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = wd.Frames[wd.FrameIndex].Backbuffer;
    barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    const VkPipelineStageFlags draws = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT; // it's also where the frame waits for the image
    if (to_draw)
        vkCmdPipelineBarrier(commands, windowed ? draws : VK_PIPELINE_STAGE_TRANSFER_BIT, draws, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    else
        vkCmdPipelineBarrier(commands, draws, windowed ? VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

static void begin_drawing(VkCommandBuffer commands) { // into the image, see drawing::plan()
    const ImGui_ImplVulkanH_Window& wd = celosia_glfw::vulkan::window_data;
    if (celosia::core::drawing::region.whole) {
        VkRenderPassBeginInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        info.renderPass = wd.RenderPass;
        info.framebuffer = wd.Frames[wd.FrameIndex].Framebuffer;
        info.renderArea.extent = { (uint32_t)wd.Width, (uint32_t)wd.Height };
        info.clearValueCount = 1;
        info.pClearValues = &wd.ClearValue;
        vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
        return;
    }
    move_image(commands, true);
    celosia_glfw::vulkan::resume(commands);
    const celosia::core::changes::t_region& to_clear = celosia::core::drawing::to_clear;
    if (to_clear.empty())
        return;
    const VkClearAttachment clear = { VK_IMAGE_ASPECT_COLOR_BIT, 0, wd.ClearValue };
    VkClearRect rects[celosia::core::changes::t_region::most];
    for (int i = 0; i < to_clear.count; i++)
        rects[i] = { celosia_glfw::vulkan::to_vulkan(to_clear.rects[i]), 0, 1 };
    vkCmdClearAttachments(commands, 1, &clear, (uint32_t)to_clear.count, rects);
}

// frames in flight cycle through slots (wd->SemaphoreIndex), each with its own command buffer, vertices, fence and acquire
// semaphore, and the slot's fence is waited on before any of them is reused. the framebuffer and the render complete semaphore belong
// to the swapchain image (wd->FrameIndex), since presenting that image is what waits on the semaphore
void celosia_glfw::vulkan::render(ImDrawData* draw_data) {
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

    if (stale.size() != wd->ImageCount)
        stale.assign(wd->ImageCount, { .whole = true });
    for (celosia::core::changes::t_region& image : stale)
        image.add(celosia::core::changes::to_draw());
    celosia::core::changes::t_region& behind = stale[wd->FrameIndex];
    celosia::core::drawing::plan(draw_data, behind, ImVec2((float)wd->Width, (float)wd->Height)); // while the window is resized the swapchain can be ahead of its events
    behind.clear();

    if (slots.size() < wd->ImageCount)
        slots.resize(wd->ImageCount);
    t_slot& slot = slots[wd->SemaphoreIndex];
    if (!celosia::core::drawing::region.empty()) { // the image can have this frame already
        begin_drawing(fd->CommandBuffer);
        if (const VkPipeline pipeline = effect_renderer::drawing_pipeline(); pipeline && constants_there)
            ImGui_ImplVulkan_RenderDrawData(draw_data, fd->CommandBuffer, &slot.vertices, pipeline);
        else {
            behind.whole = true;
            celosia::core::changes::lost.clear();
            celosia::ui::redraw();
        }
        vkCmdEndRenderPass(fd->CommandBuffer);
        move_image(fd->CommandBuffer, false);
    }
    if (timed)
        vkCmdWriteTimestamp(fd->CommandBuffer, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamps, wd->SemaphoreIndex * 2 + 1);
    check_result(vkEndCommandBuffer(fd->CommandBuffer));

    const bool windowed = wd->Surface != VK_NULL_HANDLE;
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
    changed.clip(ImRect(0.f, 0.f, (float)wd->Width, (float)wd->Height));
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
    stale.clear();
    acquired = false;
    shown = true;
    frame_pending = false;
    swapchain_rebuild = false;
    presented = 0;
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, celosia_glfw::vulkan::window_data, celosia_glfw::vulkan::swapchain_rebuild, slots, stale, acquired, presented, presented_at, shown, frame_pending, timestamps, timestamp_slots, timestamps_written);
