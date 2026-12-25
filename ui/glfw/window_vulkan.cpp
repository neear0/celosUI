#include "../glfw/ui_glfw.h"

// a window's frames: they're drawn into its canvas, and what changed is copied from there into the images the window shows. the
// ones listed at the end are the window's that is being worked with, each has its own. nothing here waits for another window

namespace {
    struct t_frame { // one on its way to the gpu. they take turns, nothing of one is used again before its fence says that the gpu is done with it
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer commands = VK_NULL_HANDLE;
        VkFence finished = VK_NULL_HANDLE;
        VkSemaphore acquired = VK_NULL_HANDLE; // the window's image can be written to
        celosia_glfw::renderer::t_geometry geometry;
        uint64_t number = 0; // of the last one, see vulkan::send()
    };
    struct t_shown { // one of the images the window shows, they take turns too
        VkImage image = VK_NULL_HANDLE;
        VkSemaphore drawn = VK_NULL_HANDLE; // the frame is in it. showing it waits for that, so it's the image's and not the frame's
        VkFence released = VK_NULL_HANDLE;  // the system doesn't need what it got to show it anymore. only with vulkan::has.release
        celosia::core::changes::t_region missed = { .whole = true }; // what changed since it got the last frame
    };
    struct t_swapchain {
        VkSwapchainKHR handle = VK_NULL_HANDLE;
        std::vector<t_shown> images;
        uint64_t number = 0; // of the last frame that went into it
    };
}
static std::array<t_frame, celosia_glfw::vulkan::frame_count> frames;
static uint32_t turn = 0;            // the frame that's next
static t_swapchain swapchain;
static std::vector<t_swapchain> old; // from before the window was resized, until neither the gpu nor the system needs them anymore
static uint32_t image = 0;           // the swapchain's the next frame goes into
static bool acquired = false;        // there is one
static VkSurfaceFormatKHR format = {};
static uint64_t presented = 0;       // the last frame's number
static std::chrono::steady_clock::time_point presented_at;
static bool shown = true;            // it's on screen, or there's no telling
static bool frame_pending = false;   // render() submitted a frame that present() still has to show
static VkFramebuffer framebuffer = VK_NULL_HANDLE; // the canvas'

static bool create_canvas() {
    using namespace celosia_glfw;
    vulkan::blank = true;
    if (!renderer::create_passes() || !vulkan::canvas.create((int)vulkan::target.width, (int)vulkan::target.height, vulkan::frame_format, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT))
        return false;
    VkFramebufferCreateInfo info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    info.renderPass = renderer::resume_pass;
    info.attachmentCount = 1;
    info.pAttachments = &vulkan::canvas.view;
    info.width = vulkan::target.width;
    info.height = vulkan::target.height;
    info.layers = 1;
    if (vkCreateFramebuffer(vulkan::device, &info, nullptr, &framebuffer) == VK_SUCCESS)
        return true;
    framebuffer = VK_NULL_HANDLE;
    return false;
}

static void destroy_canvas() { // once the frames on their way don't need it anymore
    using namespace celosia_glfw;
    if (vulkan::canvas.image || framebuffer)
        vulkan::later([image = vulkan::canvas, used = framebuffer]() mutable {
            vkDestroyFramebuffer(vulkan::device, used, nullptr);
            image.destroy();
        });
    vulkan::canvas = {};
    framebuffer = VK_NULL_HANDLE;
    vulkan::blank = true;
}

static VkSemaphore make_semaphore() {
    const VkSemaphoreCreateInfo info = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkSemaphore made = VK_NULL_HANDLE;
    celosia_glfw::vulkan::check_result(vkCreateSemaphore(celosia_glfw::vulkan::device, &info, nullptr, &made));
    return made;
}

static VkFence make_fence() { // like one that was waited for
    const VkFenceCreateInfo info = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, VK_FENCE_CREATE_SIGNALED_BIT };
    VkFence made = VK_NULL_HANDLE;
    celosia_glfw::vulkan::check_result(vkCreateFence(celosia_glfw::vulkan::device, &info, nullptr, &made));
    return made;
}

static bool create_turns() {
    using namespace celosia_glfw::vulkan;
    for (t_frame& f : frames) {
        VkCommandPoolCreateInfo pool = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
        pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool.queueFamilyIndex = queue_family;
        if (vkCreateCommandPool(device, &pool, nullptr, &f.pool) != VK_SUCCESS) {
            f.pool = VK_NULL_HANDLE;
            return false;
        }
        VkCommandBufferAllocateInfo info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
        info.commandPool = f.pool;
        info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        info.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(device, &info, &f.commands) != VK_SUCCESS)
            return false;
        f.finished = make_fence();
        f.acquired = make_semaphore();
    }
    return !celosia::platform::device_lost;
}

static void destroy_turns() { // the device has to be idle
    using namespace celosia_glfw::vulkan;
    for (t_frame& f : frames) {
        vkDestroyCommandPool(device, f.pool, nullptr); // its commands with it
        vkDestroyFence(device, f.finished, nullptr);
        vkDestroySemaphore(device, f.acquired, nullptr);
        f.geometry.vertices.destroy();
        f.geometry.indices.destroy();
        f = {};
    }
    turn = 0;
}

static void destroy_swapchain(t_swapchain& s) { // nothing may need it anymore
    using namespace celosia_glfw::vulkan;
    for (const t_shown& i : s.images) {
        vkDestroySemaphore(device, i.drawn, nullptr);
        vkDestroyFence(device, i.released, nullptr);
    }
    if (s.handle)
        vkDestroySwapchainKHR(device, s.handle, nullptr);
    s = {};
}

static bool released(const t_swapchain& s, uint64_t timeout) { // the system is done with all that was shown with it
    for (const t_shown& i : s.images)
        if (i.released && vkWaitForFences(celosia_glfw::vulkan::device, 1, &i.released, VK_TRUE, timeout) == VK_TIMEOUT)
            return false;
    return true;
}

static void free_old(uint64_t number) { // the gpu is done with the frame of that number
    std::erase_if(old, [number](t_swapchain& s) {
        if (s.number >= number || !released(s, 0)) // one after its last, that was sent once showing it had begun
            return false;
        destroy_swapchain(s);
        return true;
    });
}

static bool create_swapchain(uint32_t width, uint32_t height) { // in place of the one there is, a window can only have one that's in use
    using namespace celosia_glfw::vulkan;
    VkSurfaceCapabilitiesKHR can = {};
    check_result(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device, target.surface, &can));
    if (celosia::platform::device_lost)
        return false;
    if (can.currentExtent.width != 0xffffffff) { // the window decides
        width = can.currentExtent.width;
        height = can.currentExtent.height;
    }
    if (width == 0 || height == 0)
        return false;

    VkSwapchainCreateInfoKHR info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    info.surface = target.surface;
    info.minImageCount = larger(can.minImageCount, 2u);
    if (can.maxImageCount > 0 && info.minImageCount > can.maxImageCount)
        info.minImageCount = can.maxImageCount;
    info.imageFormat = format.format;
    info.imageColorSpace = format.colorSpace;
    info.imageExtent = { width, height };
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT; // from the canvas
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    for (const VkCompositeAlphaFlagBitsKHR alpha : { VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR, VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR }) // the last one there is, so that the window can be see-through
        if (can.supportedCompositeAlpha & alpha)
            info.compositeAlpha = alpha;
    info.presentMode = VK_PRESENT_MODE_FIFO_KHR; // vsync, same as the d3d11 swapchain
    info.clipped = VK_FALSE; // an image still has its frame when it comes back, only what changed is copied
    info.oldSwapchain = swapchain.handle;

    t_swapchain made;
    const VkResult err = vkCreateSwapchainKHR(device, &info, nullptr, &made.handle);
    if (swapchain.handle) { // it can't be used anymore either way
        if (!has.release) // there's no telling when the system is done with it, but it was never seen to take longer than this
            vkDeviceWaitIdle(device);
        old.push_back(std::move(swapchain));
        swapchain = {};
        if (!has.release)
            free_old(UINT64_MAX);
    }
    check_result(err);
    if (err != VK_SUCCESS)
        return false;

    std::vector<VkImage> images;
    uint32_t image_count = 0;
    check_result(vkGetSwapchainImagesKHR(device, made.handle, &image_count, nullptr));
    images.resize(image_count);
    check_result(vkGetSwapchainImagesKHR(device, made.handle, &image_count, images.data()));
    made.images.resize(image_count);
    for (uint32_t i = 0; i < image_count; i++) {
        made.images[i].image = images[i];
        made.images[i].drawn = make_semaphore();
        if (has.release)
            made.images[i].released = make_fence();
    }
    swapchain = std::move(made);
    target.width = width;
    target.height = height;
    return !celosia::platform::device_lost;
}

static bool make_swapchain(GLFWwindow* window) { // as big as the window is now, in place of the one it had
    using namespace celosia_glfw::vulkan;
    int width, height;
    glfwGetFramebufferSize(window, &width, &height);
    if (width <= 0 || height <= 0) // minimized, it's done later
        return false;
    if (acquired) { // its image isn't drawn into anymore, but something has to wait for the semaphore
        t_frame& f = frames[turn];
        send(VK_NULL_HANDLE, f.acquired, VK_NULL_HANDLE, VK_NULL_HANDLE);
        later([used = f.acquired] { vkDestroySemaphore(device, used, nullptr); });
        f.acquired = make_semaphore();
        acquired = false;
    }
    if (!create_swapchain((uint32_t)width, (uint32_t)height))
        return false;
    shown = true;
    destroy_canvas();
    if (create_canvas())
        return true;
    std::cerr << "[vulkan] there's no memory for the window's frames" << std::endl;
    destroy_canvas();
    return false;
}

static VkSurfaceFormatKHR choose_format() { // the first of these that the window can have, or whatever it can
    using namespace celosia_glfw::vulkan;
    uint32_t there = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device, target.surface, &there, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(there);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device, target.surface, &there, formats.data());
    if (formats.empty())
        return {};
    std::vector<VkFormat> wanted = { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_B8G8R8_UNORM, VK_FORMAT_R8G8B8_UNORM };
    if (frame_format != VK_FORMAT_UNDEFINED) // the other windows' then
        wanted = { frame_format };
    if (there == 1 && formats[0].format == VK_FORMAT_UNDEFINED) // that means any
        return { wanted[0], VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
    for (const VkFormat f : wanted)
        for (const VkSurfaceFormatKHR& has : formats)
            if (has.format == f && has.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
                return has;
    return formats[0];
}

bool celosia_glfw::vulkan::create_frames(GLFWwindow* window, t_vec2 size) {
    if (!window) {
        frame_format = VK_FORMAT_R8G8B8A8_UNORM;
        target.width = (uint32_t)size.x;
        target.height = (uint32_t)size.y;
        return create_turns() && create_canvas();
    }
    if (!create_surface(window))
        return false;
    VkBool32 can_present = false;
    vkGetPhysicalDeviceSurfaceSupportKHR(physical_device, queue_family, target.surface, &can_present);
    if (!can_present) {
        std::cerr << "[vulkan] the gpu the other windows are drawn with can't draw to this one" << std::endl;
        return false;
    }
    VkSurfaceCapabilitiesKHR capabilities = {};
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device, target.surface, &capabilities);
    if (!(capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) { // it doesn't have to, but they all do
        std::cerr << "[vulkan] the gpu can't copy to the window" << std::endl;
        return false;
    }
    format = choose_format();
    if (frame_format == VK_FORMAT_UNDEFINED)
        frame_format = format.format;
    if (format.format != frame_format || frame_format == VK_FORMAT_UNDEFINED) {
        std::cerr << "[vulkan] the window can't have the format the others have" << std::endl;
        return false;
    }
    if (!create_turns())
        return false;
    swapchain_rebuild = !make_swapchain(window);
    return !celosia::platform::device_lost;
}

void celosia_glfw::vulkan::resize_swapchain(GLFWwindow* window) {
    if (!make_swapchain(window))
        return;
    swapchain_rebuild = false;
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

static VkQueryPool timestamps = VK_NULL_HANDLE; // where a frame starts and ends on the gpu, two per t_frame. only made once platform::measure_gpu is on
static uint32_t timestamps_written = 0; // a bit per frame

static void destroy_timestamps() {
    if (timestamps)
        vkDestroyQueryPool(celosia_glfw::vulkan::device, timestamps, nullptr);
    timestamps = VK_NULL_HANDLE;
    timestamps_written = 0;
}

static void read_timestamps(uint32_t slot) { // of the last frame there, it's finished
    uint64_t times[2];
    if (!(timestamps_written & (1u << slot)) || vkGetQueryPoolResults(celosia_glfw::vulkan::device, timestamps, slot * 2, 2, sizeof(times), times, sizeof(times[0]), VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
        return;
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(celosia_glfw::vulkan::physical_device, &properties);
    celosia::platform::frame_stats.gpu_ms = (float)((double)(times[1] - times[0]) * properties.limits.timestampPeriod / 1e6);
}

static bool begin_timestamps(VkCommandBuffer commands, uint32_t slot) {
    if (!timestamps) {
        VkQueryPoolCreateInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        info.queryType = VK_QUERY_TYPE_TIMESTAMP;
        info.queryCount = celosia_glfw::vulkan::frame_count * 2;
        if (vkCreateQueryPool(celosia_glfw::vulkan::device, &info, nullptr, &timestamps) != VK_SUCCESS) {
            timestamps = VK_NULL_HANDLE;
            return false;
        }
    }
    vkCmdResetQueryPool(commands, timestamps, slot * 2, 2);
    vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timestamps, slot * 2);
    timestamps_written |= 1u << slot;
    return true;
}

static bool acquire(uint64_t timeout) { // waits for the frame whose turn it is and an image to draw into, false when there's none in time or the swapchain has to be rebuilt first
    using namespace celosia_glfw::vulkan;
    if (acquired)
        return true;
    if (!framebuffer || target.surface && !swapchain.handle) // it was minimized when it was opened, or when the device was lost
        return false;
    const t_frame& f = frames[turn];
    if (const VkResult err = vkWaitForFences(device, 1, &f.finished, VK_TRUE, timeout); err == VK_TIMEOUT)
        return false;
    else
        check_result(err);
    if (celosia::platform::device_lost)
        return false;
    done(f.number);
    free_old(f.number);
    celosia_glfw::textures::release_spare(30);
    if (!target.surface)
        return acquired = true;
    const VkResult err = vkAcquireNextImageKHR(device, swapchain.handle, timeout, f.acquired, VK_NULL_HANDLE, &image);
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
    if (!celosia::platform::low_latency || !swapchain.handle || swapchain_rebuild || celosia::platform::device_lost)
        return true;
    const float left = longest - std::chrono::duration<float>(std::chrono::steady_clock::now() - presented_at).count();
    const uint64_t timeout = (uint64_t)(clamp(seconds, 0.f, larger(left, 0.f)) * 1e9f);
    if (has.wait && !shown)
        shown = vkWaitForPresentKHR(device, swapchain.handle, presented, timeout) != VK_TIMEOUT;
    else
        shown = true;
    if (shown && acquire(timeout)) // the image is there once it's shown, without the extension this is what waits
        return true;
    return left <= 0.f || swapchain_rebuild || celosia::platform::device_lost;
}

void celosia_glfw::vulkan::resume(VkCommandBuffer commands) {
    const celosia::core::changes::t_region& region = celosia::core::drawing::region;
    const t_rect area = region.whole ? t_rect(0.f, 0.f, (float)target.width, (float)target.height) : region.bounds();
    VkRenderPassBeginInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    info.renderPass = renderer::resume_pass;
    info.framebuffer = framebuffer;
    info.renderArea = to_vulkan(area);
    vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
}

static constexpr VkClearValue nothing = {}; // the window is see-through where nothing is drawn

static void begin_drawing(VkCommandBuffer commands) { // into the canvas, see drawing::plan(). it rests in the layout for copying from it
    using namespace celosia_glfw::vulkan;
    const bool whole = celosia::core::drawing::region.whole;
    const VkImageMemoryBarrier draw_into = barrier(canvas.image, whole ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        0, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr, 1, &draw_into); // the last frame may still be copied from it
    if (whole) {
        VkRenderPassBeginInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        info.renderPass = celosia_glfw::renderer::clear_pass;
        info.framebuffer = framebuffer;
        info.renderArea.extent = { target.width, target.height };
        info.clearValueCount = 1;
        info.pClearValues = &nothing;
        vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
        return;
    }
    resume(commands);
    const celosia::core::changes::t_region& to_clear = celosia::core::drawing::to_clear;
    if (to_clear.empty())
        return;
    const VkClearAttachment clear = { VK_IMAGE_ASPECT_COLOR_BIT, 0, nothing };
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
    t_shown& to = swapchain.images[image];
    celosia::core::changes::t_region& parts = to.missed;
    const t_rect all(0.f, 0.f, (float)target.width, (float)target.height);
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
    const VkImageMemoryBarrier before = barrier(to.image, whole ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &before);
    vkCmdCopyImage(commands, canvas.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, count, copies);
    const VkImageMemoryBarrier after = barrier(to.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0);
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr, 0, nullptr, 1, &after);
}

void celosia_glfw::vulkan::render(t_draw_data* draw_data) {
    using namespace celosia::core;
    if (!acquire(target.surface ? (uint64_t)(longest * 1e9f) : UINT64_MAX)) {
        celosia::ui::redraw(); // the next one tries again
        return;
    }
    acquired = false;
    t_frame& frame = frames[turn];
    const VkCommandBuffer commands = frame.commands;

    celosia::platform::frame_stats.copied_pixels = 0;
    if (celosia::platform::measure_gpu)
        read_timestamps(turn);

    check_result(vkResetFences(device, 1, &frame.finished));
    check_result(vkResetCommandPool(device, frame.pool, 0));
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check_result(vkBeginCommandBuffer(commands, &begin));
    effect_renderer::command_buffer = commands;
    const VkDescriptorSet constants = effect_renderer::upload_constants(turn);
    const bool timed = celosia::platform::measure_gpu && begin_timestamps(commands, turn);

    changes::t_region changed = changes::to_draw();
    for (t_shown& i : swapchain.images)
        i.missed.add(changed);
    changed.whole |= blank;
    drawing::plan(draw_data, changed, t_vec2((float)target.width, (float)target.height)); // while the window is resized the canvas can be ahead of its events
    if (!drawing::region.empty()) { // it's not the same frame once more
        begin_drawing(commands);
        const VkPipeline pipeline = effect_renderer::drawing_pipeline();
        blank = !pipeline || !constants || !renderer::draw(*draw_data, commands, frame.geometry, pipeline, constants); // it's empty when there's no memory for it
        if (blank) {
            changes::lost.clear();
            celosia::ui::redraw();
        }
        end_drawing(commands);
    }
    if (target.surface)
        copy_to_window(commands);
    if (timed)
        vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamps, turn * 2 + 1);
    check_result(vkEndCommandBuffer(commands));

    frame.number = send(commands, target.surface ? frame.acquired : VK_NULL_HANDLE, target.surface ? swapchain.images[image].drawn : VK_NULL_HANDLE, frame.finished); // off-screen nothing else touches the images
    swapchain.number = frame.number;
    turn = (turn + 1) % frame_count;
    frame_pending = target.surface && !celosia::platform::device_lost;
}

void celosia_glfw::vulkan::present() {
    if (!frame_pending)
        return;
    frame_pending = false;
    const t_shown& i = swapchain.images[image];
    VkPresentInfoKHR info = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &i.drawn;
    info.swapchainCount = 1;
    info.pSwapchains = &swapchain.handle;
    info.pImageIndices = &image;
    VkRectLayerKHR parts[celosia::core::changes::t_region::most];
    VkPresentRegionKHR part = { 0, parts };
    const VkPresentRegionsKHR new_parts = { VK_STRUCTURE_TYPE_PRESENT_REGIONS_KHR, nullptr, 1, &part }; // it has to be the last one in pNext
    celosia::core::changes::t_region changed = celosia::core::changes::to_draw(); // since the last one that was presented, the image may have been older
    changed.clip(t_rect(0.f, 0.f, (float)target.width, (float)target.height));
    if (has.regions && !changed.whole && !changed.empty()) {
        for (int k = 0; k < changed.count; k++) {
            const VkRect2D rect = to_vulkan(changed.rects[k]);
            parts[part.rectangleCount++] = { rect.offset, rect.extent, 0 };
        }
        info.pNext = &new_parts;
    }
    presented++;
    const VkPresentIdKHR id = { VK_STRUCTURE_TYPE_PRESENT_ID_KHR, info.pNext, 1, &presented };
    if (has.wait)
        info.pNext = &id;
    const VkSwapchainPresentFenceInfoEXT release = { VK_STRUCTURE_TYPE_SWAPCHAIN_PRESENT_FENCE_INFO_EXT, info.pNext, 1, &i.released };
    if (has.release) {
        check_result(vkWaitForFences(device, 1, &i.released, VK_TRUE, UINT64_MAX)); // the image came back, so it's there already
        check_result(vkResetFences(device, 1, &i.released));
        info.pNext = &release;
    }
    const VkResult err = vkQueuePresentKHR(queue, &info);
    presented_at = std::chrono::steady_clock::now();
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
        destroy_turns();
        old.push_back(std::move(swapchain));
        for (t_swapchain& s : old) {
            if (!celosia::platform::device_lost)
                released(s, (uint64_t)(longest * 1e9f));
            destroy_swapchain(s);
        }
    }
    old.clear();
    swapchain = {};
    if (target.surface)
        vkDestroySurfaceKHR(instance, target.surface, nullptr);
    target = {};
    acquired = false;
    shown = true;
    frame_pending = false;
    swapchain_rebuild = false;
    presented = 0;
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, celosia_glfw::vulkan::target, celosia_glfw::vulkan::swapchain_rebuild, celosia_glfw::vulkan::canvas, celosia_glfw::vulkan::blank, framebuffer, frames, turn, swapchain, old, image, acquired, format, presented, presented_at, shown, frame_pending, timestamps, timestamps_written);
