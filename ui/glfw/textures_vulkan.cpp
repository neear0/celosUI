#include "../glfw/ui_glfw.h"
#include <algorithm>

// vulkan side of platform::create_texture(): the pixels are written into a buffer the gpu can see, and it copies them into a device
// local image before the next frame. nothing waits for that. what a t_texture points at is the descriptor set the renderer
// binds for the image. they come from pools of our own, another one is made when they're all full, so there can be as
// many images as fit in memory

struct t_pool {
    VkDescriptorPool pool = VK_NULL_HANDLE;
    uint32_t used = 0;
};
static constexpr uint32_t pool_size = 64; // textures per pool

struct t_shown { // an image that can be drawn
    celosia_glfw::vulkan::t_image image;
    VkDescriptorSet set = VK_NULL_HANDLE;
    int bytes = 4;   // of a pixel
    size_t pool = 0; // the one in pools set is from
};
static std::unordered_map<VkDescriptorSet, t_shown> list;
static std::vector<t_pool> pools;

struct t_staging : celosia_glfw::vulkan::t_mapped { // where the pixels are written to
    VkDeviceSize used = 0;
    int unused = 0; // how many frames ago it was
};
static constexpr VkDeviceSize staging_size = 256 << 10; // room for the new characters of a few frames. a larger image gets its own
static constexpr VkDeviceSize most_staged = 64 << 20;   // in all of them, but for an image that's larger by itself
static t_staging staging;            // the one that's being filled
static std::vector<t_staging> spare; // the gpu is done with these. they're used again, writing to new memory for the first time is slow
static VkDeviceSize staged = 0;      // in both and in the ones on their way

static void release(t_shown& t) {
    if (t.set) {
        vkFreeDescriptorSets(celosia_glfw::vulkan::device, pools[t.pool].pool, 1, &t.set);
        pools[t.pool].used--;
    }
    t.image.destroy();
}

static bool create_set(t_shown& t) { // from a pool with room, or a new one
    size_t index = 0;
    while (index < pools.size() && pools[index].used == pool_size)
        index++;
    if (index == pools.size()) {
        const VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, pool_size };
        VkDescriptorPoolCreateInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        info.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
        info.maxSets = pool_size;
        info.poolSizeCount = 1;
        info.pPoolSizes = &size;
        t_pool pool;
        if (vkCreateDescriptorPool(celosia_glfw::vulkan::device, &info, nullptr, &pool.pool) != VK_SUCCESS)
            return false;
        pools.push_back(pool);
    }

    t.set = celosia_glfw::renderer::create_texture_set(pools[index].pool, t.image.view);
    if (!t.set)
        return false;
    t.pool = index;
    pools[index].used++;
    return true;
}

static void retire(const t_staging& s) { // it's full, the gpu still has to read it
    celosia_glfw::vulkan::later([s] { spare.push_back(s); });
}

void celosia_glfw::textures::release_spare(int frames) {
    std::erase_if(spare, [frames](t_staging& s) {
        if (++s.unused < frames)
            return false;
        staged -= s.size;
        s.destroy();
        return true;
    });
}

static bool take_spare(t_staging& s, VkDeviceSize size) {
    const auto fits = std::find_if(spare.begin(), spare.end(), [size](const t_staging& s) { return s.size >= size && s.size / 2 <= size; });
    if (fits == spare.end())
        return false;
    s = *fits;
    s.used = s.unused = 0;
    spare.erase(fits);
    return true;
}

static bool take_staging(t_staging& s, VkDeviceSize size) {
    if (take_spare(s, size))
        return true;
    if (staged + size > most_staged && staged > 0) { // many images at once, before the first frame for example
        celosia_glfw::vulkan::finish();
        if (take_spare(s, size))
            return true;
        celosia_glfw::textures::release_spare(0);
    }
    if (!s.create(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT))
        return false;
    staged += size;
    return true;
}

static bool stage(VkDeviceSize size, t_staging* out) { // finds room for that much, at out->used
    if (size > staging_size) {
        if (!take_staging(*out, size))
            return false;
        retire(*out);
        return true;
    }
    if (staging.used + size > staging.size) {
        if (staging.buffer)
            retire(staging);
        staging = {};
        if (!take_staging(staging, staging_size))
            return false;
    }
    *out = staging;
    constexpr VkDeviceSize step = 256; // some gpus copy faster from there
    staging.used += (size + step - 1) / step * step;
    return true;
}

// copies a part of from, which is image_width wide, into the same place of the image and leaves it ready for sampling. first: it's
// the image's first
static bool upload(const unsigned char* from, int bytes, int image_width, int x, int y, int width, int height, VkImage image, bool first) {
    t_staging to;
    if (!stage((VkDeviceSize)width * height * bytes, &to))
        return false;
    const VkCommandBuffer commands = celosia_glfw::vulkan::before_frame();
    if (!commands)
        return false;
    for (int row = 0; row < height; row++)
        memcpy(to.mapped + to.used + (size_t)row * width * bytes, from + ((size_t)(y + row) * image_width + x) * bytes, (size_t)width * bytes);

    VkImageMemoryBarrier barrier = {};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    barrier.oldLayout = first ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    vkCmdPipelineBarrier(commands, first ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier); // the frames before this one may still draw with it

    VkBufferImageCopy region = {};
    region.bufferOffset = to.used;
    region.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    region.imageOffset = { x, y, 0 };
    region.imageExtent = { (uint32_t)width, (uint32_t)height, 1 };
    vkCmdCopyBufferToImage(commands, to.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
    return true;
}

void celosia_glfw::textures::destroy() {
    for (auto& [set, t] : list)
        release(t);
    list.clear();
    staging.destroy();
    staging = {};
    release_spare(0);
    staged = 0;
    for (const t_pool& pool : pools)
        vkDestroyDescriptorPool(celosia_glfw::vulkan::device, pool.pool, nullptr);
    pools.clear();
}

static void look_for_loss() { // something failed, was it because the device is gone
    if (vkDeviceWaitIdle(celosia_glfw::vulkan::device) == VK_ERROR_DEVICE_LOST)
        celosia_glfw::vulkan::check_result(VK_ERROR_DEVICE_LOST);
}

static VkDescriptorSet make(const unsigned char* pixels, int width, int height, int bytes) {
    t_shown t;
    t.bytes = bytes;
    if (!t.image.create(width, height, bytes == 1 ? VK_FORMAT_R8_UNORM : VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT) ||
        !create_set(t) ||
        !upload(pixels, bytes, width, 0, 0, width, height, t.image.image, true)) {
        release(t);
        return nullptr;
    }

    list[t.set] = t;
    return t.set;
}

void* celosia::platform::make_texture(const unsigned char* pixels, int width, int height, int bytes) {
    const VkDescriptorSet set = make(pixels, width, height, bytes);
    if (!set)
        look_for_loss();
    return (void*)set;
}

bool celosia::platform::change_texture(void* native, const unsigned char* pixels, int image_width, int x, int y, int width, int height) {
    const auto it = list.find((VkDescriptorSet)native);
    if (it == list.end())
        return false;
    const bool changed = upload(pixels, it->second.bytes, image_width, x, y, width, height, it->second.image.image, false);
    if (!changed)
        look_for_loss();
    return changed;
}

void celosia::platform::free_texture(void* native) {
    const auto it = list.find((VkDescriptorSet)native);
    if (it == list.end())
        return;
    celosia_glfw::vulkan::later([t = it->second]() mutable { release(t); }); // frames in flight may still be drawing it
    list.erase(it);
}
