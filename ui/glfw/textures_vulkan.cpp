#include "../glfw/ui_glfw.h"
#include <algorithm>

// vulkan side of platform::create_texture(): the pixels are written into a buffer the gpu can see, and it copies them into a device
// local image before the next frame. nothing waits for that. what a t_texture points at is the descriptor set ImGui's vulkan
// backend binds for the image. they come from pools of our own, another one is made when they're all full, so there can be as
// many images as fit in memory

struct t_pool {
    VkDescriptorPool pool = VK_NULL_HANDLE;
    uint32_t used = 0;
};
static constexpr uint32_t pool_size = 64; // textures per pool

struct t_image {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    size_t pool = 0; // the one in pools set is from
};
static std::unordered_map<VkDescriptorSet, t_image> list;
static std::vector<t_pool> pools;
static VkDescriptorSetLayout set_layout = VK_NULL_HANDLE; // the same as the backend's own, which makes its sets fit the pipelines
static VkSampler sampler = VK_NULL_HANDLE;

struct t_staging { // where the pixels are written to
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    unsigned char* mapped = nullptr;
    VkDeviceSize size = 0, used = 0;
    int unused = 0; // how many frames ago it was
};
static constexpr VkDeviceSize staging_size = 256 << 10; // room for the new characters of a few frames. a larger image gets its own
static constexpr VkDeviceSize most_staged = 64 << 20;   // in all of them, but for an image that's larger by itself
static t_staging staging;            // the one that's being filled
static std::vector<t_staging> spare; // the gpu is done with these. they're used again, writing to new memory for the first time is slow
static VkDeviceSize staged = 0;      // in both and in the ones on their way

static void release(const t_image& t) {
    if (t.set) {
        vkFreeDescriptorSets(celosia_glfw::vulkan::device, pools[t.pool].pool, 1, &t.set);
        pools[t.pool].used--;
    }
    if (t.view) vkDestroyImageView(celosia_glfw::vulkan::device, t.view, nullptr);
    if (t.image) vkDestroyImage(celosia_glfw::vulkan::device, t.image, nullptr);
    if (t.memory) vkFreeMemory(celosia_glfw::vulkan::device, t.memory, nullptr);
}

static bool create_shared() { // the sampler and set layout every texture uses, made with the first one
    if (set_layout) // the last one made
        return true;
    celosia_glfw::textures::destroy(); // what an attempt that failed partway left

    VkSamplerCreateInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = VK_FILTER_LINEAR;
    info.minFilter = VK_FILTER_LINEAR;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.maxAnisotropy = 1.0f;
    info.maxLod = VK_LOD_CLAMP_NONE;
    if (vkCreateSampler(celosia_glfw::vulkan::device, &info, nullptr, &sampler) != VK_SUCCESS)
        return false;

    VkDescriptorSetLayoutBinding binding = {};
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo layout = {};
    layout.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layout.bindingCount = 1;
    layout.pBindings = &binding;
    if (vkCreateDescriptorSetLayout(celosia_glfw::vulkan::device, &layout, nullptr, &set_layout) != VK_SUCCESS) {
        set_layout = VK_NULL_HANDLE;
        return false;
    }
    return true;
}

static bool create_set(t_image& t) { // from a pool with room, or a new one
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

    VkDescriptorSetAllocateInfo allocation = {};
    allocation.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocation.descriptorPool = pools[index].pool;
    allocation.descriptorSetCount = 1;
    allocation.pSetLayouts = &set_layout;
    if (vkAllocateDescriptorSets(celosia_glfw::vulkan::device, &allocation, &t.set) != VK_SUCCESS) {
        t.set = VK_NULL_HANDLE;
        return false;
    }
    t.pool = index;
    pools[index].used++;

    const VkDescriptorImageInfo image = { sampler, t.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet write = {};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = t.set;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(celosia_glfw::vulkan::device, 1, &write, 0, nullptr);
    return true;
}

static bool allocate(VkMemoryRequirements requirements, VkMemoryPropertyFlags properties, VkDeviceMemory* memory) {
    VkMemoryAllocateInfo allocation = {};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = celosia_glfw::vulkan::memory_type(requirements.memoryTypeBits, properties);
    return allocation.memoryTypeIndex != (uint32_t)-1 && vkAllocateMemory(celosia_glfw::vulkan::device, &allocation, nullptr, memory) == VK_SUCCESS;
}

static void release(t_staging& s) {
    if (s.buffer) vkDestroyBuffer(celosia_glfw::vulkan::device, s.buffer, nullptr);
    if (s.memory) vkFreeMemory(celosia_glfw::vulkan::device, s.memory, nullptr); // unmaps it too
    s = {};
}

static bool make_staging(t_staging& s, VkDeviceSize size) {
    VkBufferCreateInfo buffer = {};
    buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer.size = size;
    buffer.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    buffer.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(celosia_glfw::vulkan::device, &buffer, nullptr, &s.buffer) != VK_SUCCESS) {
        s = {};
        return false;
    }
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(celosia_glfw::vulkan::device, s.buffer, &requirements);
    if (!allocate(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &s.memory) ||
        vkBindBufferMemory(celosia_glfw::vulkan::device, s.buffer, s.memory, 0) != VK_SUCCESS ||
        vkMapMemory(celosia_glfw::vulkan::device, s.memory, 0, VK_WHOLE_SIZE, 0, (void**)&s.mapped) != VK_SUCCESS) {
        release(s);
        return false;
    }
    s.size = size;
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
        release(s);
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
    if (!make_staging(s, size))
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

// copies a part of rgba, which is image_width wide, into the same place of the image and leaves it ready for sampling. first: it's
// the image's first
static bool upload(const unsigned char* rgba, int image_width, int x, int y, int width, int height, VkImage image, bool first) {
    t_staging to;
    if (!stage((VkDeviceSize)width * height * 4, &to))
        return false;
    const VkCommandBuffer commands = celosia_glfw::vulkan::before_frame();
    if (!commands)
        return false;
    for (int row = 0; row < height; row++)
        memcpy(to.mapped + to.used + (size_t)row * width * 4, rgba + ((size_t)(y + row) * image_width + x) * 4, (size_t)width * 4);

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
    for (const auto& [set, t] : list)
        release(t);
    list.clear();
    release(staging);
    release_spare(0);
    staged = 0;
    for (const t_pool& pool : pools)
        vkDestroyDescriptorPool(celosia_glfw::vulkan::device, pool.pool, nullptr);
    pools.clear();
    if (set_layout) { vkDestroyDescriptorSetLayout(celosia_glfw::vulkan::device, set_layout, nullptr); set_layout = VK_NULL_HANDLE; }
    if (sampler) { vkDestroySampler(celosia_glfw::vulkan::device, sampler, nullptr); sampler = VK_NULL_HANDLE; }
}

static void look_for_loss() { // something failed, was it because the device is gone
    if (vkDeviceWaitIdle(celosia_glfw::vulkan::device) == VK_ERROR_DEVICE_LOST)
        celosia_glfw::vulkan::check_result(VK_ERROR_DEVICE_LOST);
}

static VkDescriptorSet make(const unsigned char* rgba, int width, int height) {
    if (!create_shared())
        return nullptr;

    t_image t;
    VkImageCreateInfo image = {};
    image.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    image.imageType = VK_IMAGE_TYPE_2D;
    image.format = VK_FORMAT_R8G8B8A8_UNORM;
    image.extent = { (uint32_t)width, (uint32_t)height, 1 };
    image.mipLevels = 1;
    image.arrayLayers = 1;
    image.samples = VK_SAMPLE_COUNT_1_BIT;
    image.tiling = VK_IMAGE_TILING_OPTIMAL;
    image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    image.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    image.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkMemoryRequirements requirements;
    if (vkCreateImage(celosia_glfw::vulkan::device, &image, nullptr, &t.image) != VK_SUCCESS)
        return nullptr;
    vkGetImageMemoryRequirements(celosia_glfw::vulkan::device, t.image, &requirements);
    if (!allocate(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &t.memory) && !allocate(requirements, 0, &t.memory)) {
        release(t);
        return nullptr;
    }

    VkImageViewCreateInfo view = {};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = t.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = image.format;
    view.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    if (vkBindImageMemory(celosia_glfw::vulkan::device, t.image, t.memory, 0) != VK_SUCCESS ||
        vkCreateImageView(celosia_glfw::vulkan::device, &view, nullptr, &t.view) != VK_SUCCESS ||
        !create_set(t) ||
        !upload(rgba, width, 0, 0, width, height, t.image, true)) {
        release(t);
        return nullptr;
    }

    list[t.set] = t;
    return t.set;
}

void* celosia::platform::make_texture(const unsigned char* rgba, int width, int height) {
    const VkDescriptorSet set = make(rgba, width, height);
    if (!set)
        look_for_loss();
    return (void*)set;
}

bool celosia::platform::change_texture(void* native, const unsigned char* rgba, int image_width, int x, int y, int width, int height) {
    const auto it = list.find((VkDescriptorSet)native);
    if (it == list.end())
        return false;
    const bool changed = upload(rgba, image_width, x, y, width, height, it->second.image, false);
    if (!changed)
        look_for_loss();
    return changed;
}

void celosia::platform::free_texture(void* native) {
    const auto it = list.find((VkDescriptorSet)native);
    if (it == list.end())
        return;
    celosia_glfw::vulkan::later([t = it->second] { release(t); }); // frames in flight may still be drawing it
    list.erase(it);
}
