#include "../glfw/ui_glfw.h"

// drawing without a window, for tests and the benchmark: frames go into the canvas like a window's, only that nothing's copied from
// it to a screen. capture() reads the last one back

void ImGui_ImplVulkanH_CreateWindowCommandBuffers(VkPhysicalDevice physical_device, VkDevice device, ImGui_ImplVulkanH_Window* wd, uint32_t queue_family, const VkAllocationCallbacks* allocator); // the backend's own, also for the swapchain's frames

static constexpr uint32_t frame_count = 2; // on their way at the same time
static bool drawn = false; // there's a frame to read back

static bool allocate(const VkMemoryRequirements& requirements, VkMemoryPropertyFlags properties, VkDeviceMemory* out) {
    VkMemoryAllocateInfo allocation = {};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = celosia_glfw::vulkan::memory_type(requirements.memoryTypeBits, properties);
    return allocation.memoryTypeIndex != (uint32_t)-1 && vkAllocateMemory(celosia_glfw::vulkan::device, &allocation, nullptr, out) == VK_SUCCESS;
}

bool celosia_glfw::offscreen::create(int width, int height) {
    ImGui_ImplVulkanH_Window* wd = &vulkan::window_data;
    vulkan::frame_format = VK_FORMAT_R8G8B8A8_UNORM;
    wd->Width = width;
    wd->Height = height;
    wd->SurfaceFormat = { vulkan::frame_format, VK_COLORSPACE_SRGB_NONLINEAR_KHR };
    wd->RenderPass = ImGui_ImplVulkanH_CreateRenderPass(vulkan::device, wd->SurfaceFormat.format, true, false, nullptr);
    wd->ImageCount = frame_count;
    wd->Frames = (ImGui_ImplVulkanH_Frame*)IM_ALLOC(sizeof(ImGui_ImplVulkanH_Frame) * frame_count);
    wd->FrameSemaphores = (ImGui_ImplVulkanH_FrameSemaphores*)IM_ALLOC(sizeof(ImGui_ImplVulkanH_FrameSemaphores) * frame_count);
    memset(wd->Frames, 0, sizeof(ImGui_ImplVulkanH_Frame) * frame_count);
    memset(wd->FrameSemaphores, 0, sizeof(ImGui_ImplVulkanH_FrameSemaphores) * frame_count);
    ImGui_ImplVulkanH_CreateWindowCommandBuffers(vulkan::physical_device, vulkan::device, wd, vulkan::queue_family, nullptr);
    return vulkan::create_canvas();
}

void celosia_glfw::offscreen::destroy() { // the device has to be idle
    ImGui_ImplVulkanH_Window* wd = &vulkan::window_data;
    for (uint32_t i = 0; i < wd->ImageCount; i++) {
        ImGui_ImplVulkanH_Frame* fd = &wd->Frames[i];
        vkDestroyCommandPool(vulkan::device, fd->CommandPool, nullptr); // its command buffer with it
        vkDestroyFence(vulkan::device, fd->Fence, nullptr);
        vkDestroySemaphore(vulkan::device, wd->FrameSemaphores[i].ImageAcquiredSemaphore, nullptr);
        vkDestroySemaphore(vulkan::device, wd->FrameSemaphores[i].RenderCompleteSemaphore, nullptr);
    }
    IM_FREE(wd->Frames);
    IM_FREE(wd->FrameSemaphores);
    vkDestroyRenderPass(vulkan::device, wd->RenderPass, nullptr);
    *wd = ImGui_ImplVulkanH_Window();
    drawn = false;
}

void celosia_glfw::offscreen::next_frame() { // in place of presenting
    ImGui_ImplVulkanH_Window* wd = &vulkan::window_data;
    drawn = true;
    wd->SemaphoreIndex = (wd->SemaphoreIndex + 1) % wd->ImageCount;
}

std::vector<unsigned char> celosia::platform::capture() {
    const ImGui_ImplVulkanH_Window* wd = &celosia_glfw::vulkan::window_data;
    const VkDevice device = celosia_glfw::vulkan::device;
    if (!drawn)
        return {};
    vkDeviceWaitIdle(device);

    struct t_readback { // freed however this returns
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkCommandPool pool = VK_NULL_HANDLE;
        ~t_readback() {
            vkDestroyCommandPool(celosia_glfw::vulkan::device, pool, nullptr);
            vkDestroyBuffer(celosia_glfw::vulkan::device, buffer, nullptr);
            vkFreeMemory(celosia_glfw::vulkan::device, memory, nullptr);
        }
    } readback;
    std::vector<unsigned char> pixels((size_t)wd->Width * wd->Height * 4);

    VkBufferCreateInfo buffer = {};
    buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer.size = pixels.size();
    buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device, &buffer, nullptr, &readback.buffer) != VK_SUCCESS)
        return {};
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, readback.buffer, &requirements);
    if (!allocate(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &readback.memory) ||
        vkBindBufferMemory(device, readback.buffer, readback.memory, 0) != VK_SUCCESS)
        return {};

    VkCommandPoolCreateInfo pool = {};
    pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool.queueFamilyIndex = celosia_glfw::vulkan::queue_family;
    if (vkCreateCommandPool(device, &pool, nullptr, &readback.pool) != VK_SUCCESS)
        return {};
    VkCommandBufferAllocateInfo allocation = {};
    allocation.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    allocation.commandPool = readback.pool;
    allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocation.commandBufferCount = 1;
    VkCommandBuffer commands;
    if (vkAllocateCommandBuffers(device, &allocation, &commands) != VK_SUCCESS)
        return {};

    VkCommandBufferBeginInfo begin = {};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(commands, &begin);
    VkBufferImageCopy region = {};
    region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    region.imageExtent = { (uint32_t)wd->Width, (uint32_t)wd->Height, 1 };
    vkCmdCopyImageToBuffer(commands, celosia_glfw::vulkan::canvas.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer, 1, &region);
    VkMemoryBarrier barrier = {};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);

    VkSubmitInfo submit = {};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    void* mapped = nullptr;
    if (vkEndCommandBuffer(commands) != VK_SUCCESS ||
        vkQueueSubmit(celosia_glfw::vulkan::queue, 1, &submit, VK_NULL_HANDLE) != VK_SUCCESS ||
        vkQueueWaitIdle(celosia_glfw::vulkan::queue) != VK_SUCCESS ||
        vkMapMemory(device, readback.memory, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS)
        return {};
    memcpy(pixels.data(), mapped, pixels.size());
    vkUnmapMemory(device, readback.memory);
    return pixels;
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, drawn);
