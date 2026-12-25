#include "../glfw/ui_glfw.h"

// reading back what's drawn without a window, for tests and the benchmark: frames go into the canvas like a window's, only that
// nothing's copied from it to a screen

std::vector<unsigned char> celosia::platform::capture() {
    const celosia_glfw::vulkan::t_target& target = celosia_glfw::vulkan::target;
    const VkDevice device = celosia_glfw::vulkan::device;
    if (target.surface || celosia_glfw::vulkan::blank)
        return {};
    vkDeviceWaitIdle(device);

    struct t_readback { // freed however this returns
        celosia_glfw::vulkan::t_mapped buffer;
        VkCommandPool pool = VK_NULL_HANDLE;
        ~t_readback() {
            vkDestroyCommandPool(celosia_glfw::vulkan::device, pool, nullptr);
            buffer.destroy();
        }
    } readback;
    std::vector<unsigned char> pixels((size_t)target.width * target.height * 4);
    if (!readback.buffer.create(pixels.size(), VK_BUFFER_USAGE_TRANSFER_DST_BIT))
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
    region.imageExtent = { target.width, target.height, 1 };
    vkCmdCopyImageToBuffer(commands, celosia_glfw::vulkan::canvas.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer.buffer, 1, &region);
    VkMemoryBarrier barrier = {};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &barrier, 0, nullptr, 0, nullptr);

    VkSubmitInfo submit = {};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    if (vkEndCommandBuffer(commands) != VK_SUCCESS ||
        vkQueueSubmit(celosia_glfw::vulkan::queue, 1, &submit, VK_NULL_HANDLE) != VK_SUCCESS ||
        vkQueueWaitIdle(celosia_glfw::vulkan::queue) != VK_SUCCESS)
        return {};
    memcpy(pixels.data(), readback.buffer.mapped, pixels.size());
    return pixels;
}
