#include "../glfw/ui_glfw.h"

// the queue everything goes to the gpu through, for all of the app's windows. what's sent is counted: once the gpu is done with
// one, it's done with all that was sent before it too. so what a frame on its way may still use is freed a few frames later
// instead of waiting for the gpu

namespace {
    struct t_unused {
        uint64_t number = 0; // of the last frame that may use it
        std::function<void()> free;
    };
}
static uint64_t sent = 0; // the last one's number
static std::vector<t_unused> unused; // the ones that can go first are in front
static VkCommandPool pool = VK_NULL_HANDLE;
static VkCommandBuffer first = VK_NULL_HANDLE; // see before_frame(), null when nothing was recorded since the last frame
static std::vector<VkCommandBuffer> spare;     // the gpu is done with these

void celosia_glfw::vulkan::later(std::function<void()> free) { unused.push_back({ sent + 1, std::move(free) }); }

void celosia_glfw::vulkan::done(uint64_t number) {
    size_t count = 0;
    while (count < unused.size() && unused[count].number <= number)
        unused[count++].free();
    unused.erase(unused.begin(), unused.begin() + count);
}

VkCommandBuffer celosia_glfw::vulkan::before_frame() {
    if (first)
        return first;
    if (!pool) {
        VkCommandPoolCreateInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        info.queueFamilyIndex = queue_family;
        if (vkCreateCommandPool(device, &info, nullptr, &pool) != VK_SUCCESS)
            return VK_NULL_HANDLE;
    }
    if (spare.empty()) {
        VkCommandBufferAllocateInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        info.commandPool = pool;
        info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        info.commandBufferCount = 1;
        VkCommandBuffer made;
        if (vkAllocateCommandBuffers(device, &info, &made) != VK_SUCCESS)
            return VK_NULL_HANDLE;
        spare.push_back(made);
    }
    VkCommandBufferBeginInfo begin = {};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(spare.back(), &begin) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    first = spare.back();
    spare.pop_back();
    return first;
}

uint64_t celosia_glfw::vulkan::send(VkCommandBuffer frame, VkSemaphore image, VkSemaphore drawn, VkFence fence) {
    VkCommandBuffer commands[2];
    uint32_t count = 0;
    if (first) {
        check_result(vkEndCommandBuffer(first));
        later([used = first] { spare.push_back(used); });
        commands[count++] = first;
        first = VK_NULL_HANDLE;
    }
    if (frame)
        commands[count++] = frame;
    const VkPipelineStageFlags drawing = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT; // the rest doesn't need the image
    VkSubmitInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    info.waitSemaphoreCount = image ? 1 : 0;
    info.pWaitSemaphores = &image;
    info.pWaitDstStageMask = &drawing;
    info.commandBufferCount = count;
    info.pCommandBuffers = commands;
    info.signalSemaphoreCount = drawn ? 1 : 0;
    info.pSignalSemaphores = &drawn;
    check_result(vkQueueSubmit(queue, 1, &info, fence));
    return ++sent;
}

void celosia_glfw::vulkan::send_uploads() {
    if (first)
        send(VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE);
}

void celosia_glfw::vulkan::finish() {
    send_uploads();
    if (unused.empty())
        return;
    vkQueueWaitIdle(queue); // when the device is lost the next frame notices
    done(sent + 1);
}

void celosia_glfw::vulkan::destroy_queue() {
    done(sent + 1);
    if (pool)
        vkDestroyCommandPool(device, pool, nullptr); // the command buffers with it
    pool = VK_NULL_HANDLE;
    first = VK_NULL_HANDLE;
    spare.clear();
}
