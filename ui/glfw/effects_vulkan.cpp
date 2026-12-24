#include "../glfw/ui_glfw.h"
#include "shaders/cover_spirv.h"
#include "shaders/halve_spirv.h"
#include "shaders/soften_spirv.h"
#include "../resources/loading.h"

// vulkan side of celosia::effects: every effect is a pipeline made from ImGui's own (same vertex shader, layout and blending,
// except those reading the backdrop, which don't blend) with the effect's fragment shader, which the draw list callback binds. the constants of all of a frame's effects
// go into one buffer, each effect binds it where its own start. the batch, for the effects drawn without a pipeline of their own, is at the front.
// the blur needs what's been drawn so far: copies can't happen inside a render pass, so the pass is ended, the frame
// is copied into the backdrop image, and drawing resumes in a render pass that keeps what's there. in between the copy is
// blurred, in render passes of their own into the backdrop's smaller levels.

// the driver takes a few milliseconds for each, many more when it's a shader it doesn't know yet, so they're made while the app starts
namespace {
    struct t_pipeline {
        VkResult result = VK_SUCCESS;
        VkPipeline handle = VK_NULL_HANDLE;
    };
}
enum { drawing, halve, soften, shaders }; // ImGui's own and the blur's, then one per shader by t_shader::index
static std::vector<celosia::t_loading<t_pipeline>> pipelines;

static VkSampler sampler = VK_NULL_HANDLE;        // the blur reads near the frame's edges, ImGui's sampler repeats
static celosia_glfw::vulkan::t_image backdrop;    // copy of the frame the blur reads from. it's kept, a later frame may not need another one
static bool backdrop_used = false;                // something was copied into it
struct t_level { // of the backdrop, the blur draws into the smaller ones. see core::drawing::passes()
    VkImageView view = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
};
static std::vector<t_level> levels;
static VkDescriptorPool backdrop_pool = VK_NULL_HANDLE;
static VkRenderPass level_pass = VK_NULL_HANDLE;
struct t_constant_buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    unsigned char* mapped = nullptr;
    VkDeviceSize size = 0;
    VkDescriptorSet set = VK_NULL_HANDLE;
};
static std::vector<t_constant_buffer> constant_buffers; // one per frame in flight
static VkDescriptorPool constant_pool = VK_NULL_HANDLE;
static VkDeviceSize alignment = 256;                    // of an effect's constants in the buffer
static std::vector<uint32_t> offsets;                   // of each effect's this frame
static VkDescriptorSet current_constants = VK_NULL_HANDLE; // the frame's
static constexpr VkDeviceSize constants_range = celosia::effects::max_batched * sizeof(celosia::effects::t_batched); // what a shader can see, 16 kb is as much as every device has to allow
static_assert(constants_range <= 16384 && celosia::effects::t_fill::max_floats * sizeof(float) <= constants_range);

static VkDescriptorSet backdrop_set = VK_NULL_HANDLE; // what the blur is drawn with, null when there was no memory for it

static VkShaderModule make_module(const void* code, size_t size) {
    VkShaderModuleCreateInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    info.codeSize = size;
    info.pCode = (const uint32_t*)code;
    VkShaderModule module;
    return vkCreateShaderModule(celosia_glfw::vulkan::device, &info, nullptr, &module) == VK_SUCCESS ? module : VK_NULL_HANDLE;
}

static t_pipeline make_pipeline(VkRenderPass pass, VkShaderModule fragment = VK_NULL_HANDLE, bool blend = true, VkShaderModule vertex = VK_NULL_HANDLE) {
    t_pipeline out;
    out.result = ImGui_ImplVulkan_CreatePipeline(&out.handle, pass, fragment, blend, vertex);
    return out;
}

static t_pipeline make_level_pipeline(const void* code, size_t size) { // for drawing into the backdrop's levels
    const VkShaderModule vertex = make_module(cover_spirv, sizeof(cover_spirv)), fragment = make_module(code, size);
    const t_pipeline out = vertex && fragment ? make_pipeline(level_pass, fragment, false, vertex) : t_pipeline{ VK_ERROR_OUT_OF_HOST_MEMORY };
    vkDestroyShaderModule(celosia_glfw::vulkan::device, vertex, nullptr);
    vkDestroyShaderModule(celosia_glfw::vulkan::device, fragment, nullptr);
    return out;
}

static t_pipeline make_effect_pipeline(const celosia::effects::t_shader& shader, const void* code, size_t size) {
    const VkShaderModule module = make_module(code, size);
    if (module == VK_NULL_HANDLE)
        return { VK_ERROR_OUT_OF_HOST_MEMORY };
    const t_pipeline out = make_pipeline(celosia_glfw::vulkan::resume_pass, module, !(shader.uses & celosia::effects::uses_backdrop));
    vkDestroyShaderModule(celosia_glfw::vulkan::device, module, nullptr); // the pipeline doesn't need it anymore
    return out;
}

static VkPipeline get(size_t index) { // null when it couldn't be made, the device is lost then
    const t_pipeline& p = pipelines[index].get();
    celosia_glfw::vulkan::check_result(p.result);
    return p.handle;
}

static void bind(size_t index) {
    if (const VkPipeline pipeline = get(index))
        vkCmdBindPipeline(celosia_glfw::effect_renderer::command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
}

VkPipeline celosia_glfw::effect_renderer::drawing_pipeline() { return get(drawing); }

bool celosia::platform::replace_shader(const effects::t_shader& shader, const void* code, size_t size) {
    const size_t index = shaders + (size_t)shader.index;
    if (index >= pipelines.size())
        return false;
    const t_pipeline made = make_effect_pipeline(shader, code, size);
    if (made.result != VK_SUCCESS)
        return false;
    celosia_glfw::vulkan::later([old = get(index)] { vkDestroyPipeline(celosia_glfw::vulkan::device, old, nullptr); });
    pipelines[index].get() = made;
    return true;
}

static void free_buffer(t_constant_buffer& b) { // the set stays
    vkDestroyBuffer(celosia_glfw::vulkan::device, b.buffer, nullptr);
    vkFreeMemory(celosia_glfw::vulkan::device, b.memory, nullptr); // unmaps it too
    b.buffer = VK_NULL_HANDLE;
    b.memory = VK_NULL_HANDLE;
    b.mapped = nullptr;
    b.size = 0;
}

static void destroy_constants() {
    for (t_constant_buffer& b : constant_buffers)
        free_buffer(b);
    constant_buffers.clear();
    if (constant_pool) // the sets with it
        vkDestroyDescriptorPool(celosia_glfw::vulkan::device, constant_pool, nullptr);
    constant_pool = VK_NULL_HANDLE;
    current_constants = VK_NULL_HANDLE;
}

static bool create_constants(uint32_t frames) { // a set per frame, their buffers are made once it's known how big
    destroy_constants();
    VkDescriptorPoolSize pool_size = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, frames };
    VkDescriptorPoolCreateInfo pool = {};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = frames;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &pool_size;
    if (vkCreateDescriptorPool(celosia_glfw::vulkan::device, &pool, nullptr, &constant_pool) != VK_SUCCESS)
        return false;
    constant_buffers.resize(frames);
    const VkDescriptorSetLayout layout = ImGui_ImplVulkan_GetConstantsSetLayout();
    for (t_constant_buffer& b : constant_buffers) {
        VkDescriptorSetAllocateInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        info.descriptorPool = constant_pool;
        info.descriptorSetCount = 1;
        info.pSetLayouts = &layout;
        if (vkAllocateDescriptorSets(celosia_glfw::vulkan::device, &info, &b.set) != VK_SUCCESS)
            return false;
    }
    return true;
}

static bool make_buffer(t_constant_buffer& b, VkDeviceSize size) {
    const VkDevice device = celosia_glfw::vulkan::device;
    VkBufferCreateInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device, &info, nullptr, &b.buffer) != VK_SUCCESS)
        return false;
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, b.buffer, &requirements);
    VkMemoryAllocateInfo allocation = {};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = celosia_glfw::vulkan::memory_type(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); // there's always one
    if (vkAllocateMemory(device, &allocation, nullptr, &b.memory) != VK_SUCCESS || vkBindBufferMemory(device, b.buffer, b.memory, 0) != VK_SUCCESS ||
        vkMapMemory(device, b.memory, 0, VK_WHOLE_SIZE, 0, (void**)&b.mapped) != VK_SUCCESS)
        return false;
    b.size = size;

    VkDescriptorBufferInfo range = { b.buffer, 0, constants_range };
    VkWriteDescriptorSet write = {};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = b.set;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    write.pBufferInfo = &range;
    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    return true;
}

bool celosia_glfw::effect_renderer::upload_constants(uint32_t slot, uint32_t slots) {
    using namespace celosia::effects;
    current_constants = VK_NULL_HANDLE;
    if (constant_buffers.size() != slots && !create_constants(slots)) // it's the first frame, or the swapchain was rebuilt with another number of images and the device was idle then
        return false;

    offsets.resize(commands.size());
    VkDeviceSize needed = constants_range; // the batch
    for (size_t i = 0; i < commands.size(); i++) {
        offsets[i] = (uint32_t)needed;
        needed += (commands[i].floats * sizeof(float) + alignment - 1) / alignment * alignment;
    }
    needed += constants_range; // the last one's range has to end inside the buffer as well

    t_constant_buffer& b = constant_buffers[slot];
    if (b.size < needed) {
        free_buffer(b); // the slot's last frame is finished
        if (!make_buffer(b, needed * 2)) {
            free_buffer(b);
            return false;
        }
    }
    memcpy(b.mapped, batch.data(), batch.size() * sizeof(t_batched));
    for (size_t i = 0; i < commands.size(); i++)
        memcpy(b.mapped + offsets[i], &constants[commands[i].first], commands[i].floats * sizeof(float));
    current_constants = b.set;
    ImGui_ImplVulkan_SetConstants(b.set, 0);
    return true;
}

bool celosia_glfw::effect_renderer::create() {
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(celosia_glfw::vulkan::physical_device, &properties);
    alignment = ImMax(properties.limits.minUniformBufferOffsetAlignment, (VkDeviceSize)16);

    level_pass = ImGui_ImplVulkanH_CreateRenderPass(celosia_glfw::vulkan::device, celosia_glfw::vulkan::frame_format, false, false, nullptr);
    pipelines.emplace_back([] { return make_pipeline(celosia_glfw::vulkan::resume_pass); });
    pipelines.emplace_back([] { return make_level_pipeline(halve_spirv, sizeof(halve_spirv)); });
    pipelines.emplace_back([] { return make_level_pipeline(soften_spirv, sizeof(soften_spirv)); });
    for (const celosia::effects::t_shader* shader : celosia::effects::all())
        pipelines.emplace_back([shader] { return make_effect_pipeline(*shader, shader->code, shader->size); });

    VkSamplerCreateInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.magFilter = VK_FILTER_LINEAR;
    info.minFilter = VK_FILTER_LINEAR;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.maxAnisotropy = 1.0f;
    info.maxLod = VK_LOD_CLAMP_NONE;
    return vkCreateSampler(celosia_glfw::vulkan::device, &info, nullptr, &sampler) == VK_SUCCESS;
}

static bool make_backdrop() {
    const ImGui_ImplVulkanH_Window* wd = &celosia_glfw::vulkan::window_data;
    if (!celosia_glfw::vulkan::canvas.image) // it's minimized, the backdrop is made along with it
        return true;
    const uint32_t level_count = (uint32_t)celosia::effects::backdrop_levels(wd->Width, wd->Height);
    if (!backdrop.create(wd->Width, wd->Height, wd->SurfaceFormat.format, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, level_count))
        return false;

    const VkDescriptorPoolSize pool_size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, level_count + 1 };
    VkDescriptorPoolCreateInfo pool = {};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = level_count + 1;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &pool_size;
    if (vkCreateDescriptorPool(celosia_glfw::vulkan::device, &pool, nullptr, &backdrop_pool) != VK_SUCCESS)
        return false;

    VkImageViewCreateInfo view = {};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = backdrop.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = wd->SurfaceFormat.format;
    levels.resize(level_count);
    for (uint32_t i = 0; i < level_count; i++) {
        t_level& level = levels[i];
        view.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, i, 1, 0, 1 };
        if (vkCreateImageView(celosia_glfw::vulkan::device, &view, nullptr, &level.view) != VK_SUCCESS)
            return false;
        VkFramebufferCreateInfo framebuffer = {};
        framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebuffer.renderPass = level_pass;
        framebuffer.attachmentCount = 1;
        framebuffer.pAttachments = &level.view;
        framebuffer.width = (uint32_t)wd->Width >> i;
        framebuffer.height = (uint32_t)wd->Height >> i;
        framebuffer.layers = 1;
        if (vkCreateFramebuffer(celosia_glfw::vulkan::device, &framebuffer, nullptr, &level.framebuffer) != VK_SUCCESS)
            return false;
        level.set = ImGui_ImplVulkan_AddTexture(backdrop_pool, sampler, level.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    backdrop_set = ImGui_ImplVulkan_AddTexture(backdrop_pool, sampler, backdrop.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return true;
}

void celosia_glfw::effect_renderer::create_backdrop() {
    if (!make_backdrop()) { // the blur draws a plain panel instead, see backdrop_texture()
        std::cerr << "[vulkan] couldn't make the blur's copy of the frame, it draws plain panels" << std::endl;
        destroy_backdrop();
    }
}

void celosia_glfw::effect_renderer::destroy_backdrop() { // the device has to be idle
    celosia::core::changes::lost.clear();
    backdrop_used = false;
    if (backdrop_pool) { vkDestroyDescriptorPool(celosia_glfw::vulkan::device, backdrop_pool, nullptr); backdrop_pool = VK_NULL_HANDLE; } // the sets with it
    backdrop_set = VK_NULL_HANDLE;
    for (t_level& level : levels) {
        vkDestroyFramebuffer(celosia_glfw::vulkan::device, level.framebuffer, nullptr);
        vkDestroyImageView(celosia_glfw::vulkan::device, level.view, nullptr);
    }
    levels.clear();
    backdrop.destroy();
}

void celosia_glfw::effect_renderer::destroy_window() { // the device has to be idle
    destroy_backdrop();
    destroy_constants();
}

void celosia_glfw::effect_renderer::destroy() { // after the windows'
    for (celosia::t_loading<t_pipeline>& p : pipelines)
        p.stop(); // no thread should begin with another one while the first ones are waited for
    for (celosia::t_loading<t_pipeline>& p : pipelines)
        vkDestroyPipeline(celosia_glfw::vulkan::device, p.get().handle, nullptr);
    pipelines.clear();
    if (level_pass) { vkDestroyRenderPass(celosia_glfw::vulkan::device, level_pass, nullptr); level_pass = VK_NULL_HANDLE; }
    if (sampler) { vkDestroySampler(celosia_glfw::vulkan::device, sampler, nullptr); sampler = VK_NULL_HANDLE; }
}

static void blur_backdrop(const celosia::core::drawing::t_copy& copy) { // after the copy, into the smaller levels. outside of a render pass
    const ImGui_ImplVulkanH_Window* wd = &celosia_glfw::vulkan::window_data;
    celosia::core::drawing::t_pass passes[4];
    const int count = celosia::core::drawing::passes(copy, wd->Width, wd->Height, passes);
    if (count == 0)
        return;
    const VkCommandBuffer commands = celosia_glfw::effect_renderer::command_buffer;
    const VkPipelineLayout layout = ImGui_ImplVulkan_GetPipelineLayout();
    for (int i = 0; i < count; i++) {
        const celosia::core::drawing::t_pass& pass = passes[i];
        const VkExtent2D size = { (uint32_t)(wd->Width >> pass.level), (uint32_t)(wd->Height >> pass.level) };
        const VkImageMemoryBarrier draw_into = celosia_glfw::vulkan::barrier(backdrop.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, (uint32_t)pass.level, 1);
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr, 1, &draw_into);

        VkRenderPassBeginInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        info.renderPass = pass.parts.count == 1 ? level_pass : celosia_glfw::vulkan::resume_pass; // what's between them stays
        info.framebuffer = levels[pass.level].framebuffer;
        info.renderArea = celosia_glfw::vulkan::to_vulkan(pass.parts.bounds());
        vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
        const VkViewport viewport = { 0.f, 0.f, (float)size.width, (float)size.height, 0.f, 1.f };
        vkCmdSetViewport(commands, 0, 1, &viewport);
        bind(pass.soften ? soften : halve);
        const VkDescriptorSet sets[2] = { levels[pass.level - 1].set, current_constants };
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 2, sets, 1, &offsets[copy.soften]);
        for (int k = 0; k < pass.parts.count; k++) {
            const VkRect2D part = celosia_glfw::vulkan::to_vulkan(pass.parts.rects[k]);
            vkCmdSetScissor(commands, 0, 1, &part);
            vkCmdDraw(commands, 3, 1, 0, 0);
        }
        vkCmdEndRenderPass(commands);

        const VkImageMemoryBarrier read = celosia_glfw::vulkan::barrier(backdrop.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, (uint32_t)pass.level, 1);
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &read);
    }
    const VkViewport viewport = { 0.f, 0.f, (float)wd->Width, (float)wd->Height, 0.f, 1.f }; // ImGui's, the scissor and texture are set for every draw
    vkCmdSetViewport(commands, 0, 1, &viewport);
}

static void copy_frame(const celosia::core::drawing::t_copy& copy) {
    using namespace celosia_glfw;
    const VkImage frame = vulkan::canvas.image;

    vkCmdEndRenderPass(effect_renderer::command_buffer);

    if (!backdrop_used) { // the first time there's nothing in any of its levels
        const VkImageMemoryBarrier made = vulkan::barrier(backdrop.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, VK_ACCESS_SHADER_READ_BIT);
        vkCmdPipelineBarrier(effect_renderer::command_buffer, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &made);
        backdrop_used = true;
    }
    VkImageMemoryBarrier before[2] = {
        vulkan::barrier(frame, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT),
        vulkan::barrier(backdrop.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, 0, 1), // earlier blurs may still be reading it. the rest of it stays for glass that's still the same
    };
    vkCmdPipelineBarrier(effect_renderer::command_buffer,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        0, 0, nullptr, 0, nullptr, 2, before);

    VkImageCopy parts[celosia::core::changes::t_region::most];
    for (int i = 0; i < copy.parts.count; i++)
        parts[i] = vulkan::to_copy(copy.parts.rects[i]);
    celosia::platform::frame_stats.copied_pixels += (int)copy.parts.pixels();
    vkCmdCopyImage(effect_renderer::command_buffer, frame, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, backdrop.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (uint32_t)copy.parts.count, parts);

    VkImageMemoryBarrier after[2] = {
        vulkan::barrier(frame, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
        vulkan::barrier(backdrop.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, 0, 1),
    };
    vkCmdPipelineBarrier(effect_renderer::command_buffer,
        VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
        0, 0, nullptr, 0, nullptr, 2, after);

    blur_backdrop(copy);
    vulkan::resume(effect_renderer::command_buffer); // bound pipeline, buffers and dynamic state carry over
}

void celosia::platform::draw_effect(const ImDrawList*, const ImDrawCmd* command) {
    const size_t index = (size_t)(intptr_t)command->UserCallbackData;
    const effects::t_command& effect = effects::commands[index];
    if (effect.copy >= 0)
        copy_frame(core::drawing::copies[effect.copy]);
    const VkCommandBuffer commands = celosia_glfw::effect_renderer::command_buffer;
    bind(shaders + effect.shader->index);
    VkDescriptorSet sets[1 + effects::max_textures] = { current_constants };
    uint32_t count = 1;
    for (const ImTextureID texture : effect.textures)
        if (texture)
            sets[count++] = *(const VkDescriptorSet*)texture;
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, ImGui_ImplVulkan_GetPipelineLayout(), 1, count, sets, 1, &offsets[index]);
}

ImTextureID celosia::platform::backdrop_texture() {
    return backdrop_set ? &backdrop_set : nullptr;
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, backdrop, backdrop_used, levels, backdrop_pool, backdrop_set, constant_buffers, constant_pool);
