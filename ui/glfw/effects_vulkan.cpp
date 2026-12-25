#include "../glfw/ui_glfw.h"
#include "shaders/drawing_spirv.h"
#include "shaders/halve_spirv.h"
#include "shaders/soften_spirv.h"
#include "../resources/loading.h"

// vulkan side of celosia::effects: every effect is a pipeline like the renderer's own (same vertex shader, layout and blending,
// except those reading the backdrop, which don't blend) with the effect's pixel shader, which the draw list callback binds. the constants of all of a frame's effects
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
enum { drawing, halve, soften, shaders }; // what everything else is drawn with and the blur's, then one per shader by t_shader::index
static std::vector<celosia::t_loading<t_pipeline>> pipelines;

static celosia_glfw::vulkan::t_image backdrop;    // copy of the frame the blur reads from. it's kept, a later frame may not need another one
static bool backdrop_wanted = false;              // by an effect, an app without glass doesn't pay for it
static bool backdrop_used = false;                // something was copied into it
struct t_level { // of the backdrop, the blur draws into the smaller ones. see core::drawing::passes()
    VkImageView view = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
};
static std::vector<t_level> levels;
static VkDescriptorPool backdrop_pool = VK_NULL_HANDLE;
struct t_frame_constants : celosia_glfw::vulkan::t_mapped {
    VkDescriptorSet set = VK_NULL_HANDLE;
};
static std::array<t_frame_constants, celosia_glfw::vulkan::frame_count> constant_buffers; // one per frame on its way
static VkDescriptorPool constant_pool = VK_NULL_HANDLE;
static VkDeviceSize alignment = 256;                    // of an effect's constants in the buffer
static std::vector<uint32_t> offsets;                   // of each effect's this frame
static VkDescriptorSet current_constants = VK_NULL_HANDLE; // the frame's
static constexpr VkDeviceSize constants_range = celosia::effects::max_batched * sizeof(celosia::effects::t_batched); // what a shader can see, 16 kb is as much as every device has to allow
static_assert(constants_range <= 16384 && celosia::effects::t_fill::max_floats * sizeof(float) <= constants_range);

static VkDescriptorSet backdrop_set = VK_NULL_HANDLE; // what the blur is drawn with, null when there was no memory for it

static t_pipeline make_pipeline(const void* code, size_t size, bool blend = true, bool covers = false) {
    t_pipeline out;
    out.result = celosia_glfw::renderer::create_pipeline(&out.handle, code, size, blend, covers);
    return out;
}

static t_pipeline make_effect_pipeline(const celosia::effects::t_shader& shader, const void* code, size_t size) {
    return make_pipeline(code, size, !(shader.uses & celosia::effects::uses_backdrop));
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

static void destroy_constants() {
    for (t_frame_constants& b : constant_buffers) {
        b.destroy();
        b.set = VK_NULL_HANDLE;
    }
    if (constant_pool) // the sets with it
        vkDestroyDescriptorPool(celosia_glfw::vulkan::device, constant_pool, nullptr);
    constant_pool = VK_NULL_HANDLE;
    current_constants = VK_NULL_HANDLE;
}

static bool create_constants() { // a set per frame, their buffers are made once it's known how big
    destroy_constants();
    const VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, celosia_glfw::vulkan::frame_count };
    VkDescriptorPoolCreateInfo pool = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    pool.maxSets = size.descriptorCount;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    if (vkCreateDescriptorPool(celosia_glfw::vulkan::device, &pool, nullptr, &constant_pool) != VK_SUCCESS) {
        constant_pool = VK_NULL_HANDLE;
        return false;
    }
    for (t_frame_constants& b : constant_buffers) {
        VkDescriptorSetAllocateInfo info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        info.descriptorPool = constant_pool;
        info.descriptorSetCount = 1;
        info.pSetLayouts = &celosia_glfw::renderer::constants_layout;
        if (vkAllocateDescriptorSets(celosia_glfw::vulkan::device, &info, &b.set) != VK_SUCCESS) {
            destroy_constants(); // the next frame tries again
            return false;
        }
    }
    return true;
}

static bool grow(t_frame_constants& b, VkDeviceSize size) {
    if (!b.replace(size, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT))
        return false;
    const VkDescriptorBufferInfo range = { b.buffer, 0, constants_range };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    write.dstSet = b.set;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    write.pBufferInfo = &range;
    vkUpdateDescriptorSets(celosia_glfw::vulkan::device, 1, &write, 0, nullptr);
    return true;
}

VkDescriptorSet celosia_glfw::effect_renderer::upload_constants(uint32_t slot) {
    using namespace celosia::effects;
    current_constants = VK_NULL_HANDLE;
    if (!constant_pool && !create_constants())
        return VK_NULL_HANDLE;

    offsets.resize(commands.size());
    VkDeviceSize needed = constants_range; // the batch
    for (size_t i = 0; i < commands.size(); i++) {
        offsets[i] = (uint32_t)needed;
        needed += (commands[i].floats * sizeof(float) + alignment - 1) / alignment * alignment;
    }
    needed += constants_range; // the last one's range has to end inside the buffer as well

    t_frame_constants& b = constant_buffers[slot];
    if (b.size < needed && !grow(b, needed * 2)) // the slot's last frame is finished
        return VK_NULL_HANDLE;
    memcpy(b.mapped, batch.data(), batch.size() * sizeof(t_batched));
    for (size_t i = 0; i < commands.size(); i++)
        memcpy(b.mapped + offsets[i], &constants[commands[i].first], commands[i].floats * sizeof(float));
    return current_constants = b.set;
}

bool celosia_glfw::effect_renderer::create() {
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(celosia_glfw::vulkan::physical_device, &properties);
    alignment = larger(properties.limits.minUniformBufferOffsetAlignment, (VkDeviceSize)16);

    pipelines.emplace_back([] { return make_pipeline(drawing_spirv, sizeof(drawing_spirv)); });
    pipelines.emplace_back([] { return make_pipeline(halve_spirv, sizeof(halve_spirv), false, true); });
    pipelines.emplace_back([] { return make_pipeline(soften_spirv, sizeof(soften_spirv), false, true); });
    for (const celosia::effects::t_shader* shader : celosia::effects::all())
        pipelines.emplace_back([shader] { return make_effect_pipeline(*shader, shader->code, shader->size); });
    return true;
}

static bool make_backdrop() {
    const celosia_glfw::vulkan::t_target& target = celosia_glfw::vulkan::target;
    if (!celosia_glfw::vulkan::canvas.image) // it's minimized, the backdrop is made along with it
        return true;
    const uint32_t level_count = (uint32_t)celosia::effects::backdrop_levels((int)target.width, (int)target.height);
    if (!backdrop.create((int)target.width, (int)target.height, celosia_glfw::vulkan::frame_format, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, level_count))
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
    view.format = celosia_glfw::vulkan::frame_format;
    levels.resize(level_count);
    for (uint32_t i = 0; i < level_count; i++) {
        t_level& level = levels[i];
        view.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, i, 1, 0, 1 };
        if (vkCreateImageView(celosia_glfw::vulkan::device, &view, nullptr, &level.view) != VK_SUCCESS)
            return false;
        VkFramebufferCreateInfo framebuffer = {};
        framebuffer.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebuffer.renderPass = celosia_glfw::renderer::cover_pass;
        framebuffer.attachmentCount = 1;
        framebuffer.pAttachments = &level.view;
        framebuffer.width = target.width >> i;
        framebuffer.height = target.height >> i;
        framebuffer.layers = 1;
        if (vkCreateFramebuffer(celosia_glfw::vulkan::device, &framebuffer, nullptr, &level.framebuffer) != VK_SUCCESS)
            return false;
        level.set = celosia_glfw::renderer::create_texture_set(backdrop_pool, level.view);
        if (!level.set)
            return false;
    }
    backdrop_set = celosia_glfw::renderer::create_texture_set(backdrop_pool, backdrop.view);
    return backdrop_set != VK_NULL_HANDLE;
}

static void free_backdrop(celosia_glfw::vulkan::t_image& image, const std::vector<t_level>& levels, VkDescriptorPool pool) {
    vkDestroyDescriptorPool(celosia_glfw::vulkan::device, pool, nullptr); // the sets with it
    for (const t_level& level : levels) {
        vkDestroyFramebuffer(celosia_glfw::vulkan::device, level.framebuffer, nullptr);
        vkDestroyImageView(celosia_glfw::vulkan::device, level.view, nullptr);
    }
    image.destroy();
}

static void destroy_backdrop() { // once the frames on their way don't need it anymore
    celosia::core::changes::lost.clear();
    if (backdrop.image)
        celosia_glfw::vulkan::later([image = backdrop, levels = std::move(levels), pool = backdrop_pool]() mutable { free_backdrop(image, levels, pool); });
    backdrop = {};
    levels.clear();
    backdrop_pool = VK_NULL_HANDLE;
    backdrop_set = VK_NULL_HANDLE;
    backdrop_used = false;
}

void celosia_glfw::effect_renderer::create_backdrop() {
    destroy_backdrop();
    if (backdrop_wanted && !make_backdrop()) { // the blur draws a plain panel instead, see backdrop_texture()
        std::cerr << "[vulkan] couldn't make the blur's copy of the frame, it draws plain panels" << std::endl;
        destroy_backdrop();
    }
}

void celosia_glfw::effect_renderer::destroy_window() {
    destroy_backdrop();
    destroy_constants();
}

void celosia_glfw::effect_renderer::destroy() { // after the windows'
    for (celosia::t_loading<t_pipeline>& p : pipelines)
        p.stop(); // no thread should begin with another one while the first ones are waited for
    for (celosia::t_loading<t_pipeline>& p : pipelines)
        vkDestroyPipeline(celosia_glfw::vulkan::device, p.get().handle, nullptr);
    pipelines.clear();
}

static void blur_backdrop(const celosia::core::drawing::t_copy& copy) { // after the copy, into the smaller levels. outside of a render pass
    const celosia_glfw::vulkan::t_target& target = celosia_glfw::vulkan::target;
    celosia::core::drawing::t_pass passes[4];
    const int count = celosia::core::drawing::passes(copy, (int)target.width, (int)target.height, passes);
    if (count == 0)
        return;
    const VkCommandBuffer commands = celosia_glfw::effect_renderer::command_buffer;
    for (int i = 0; i < count; i++) {
        const celosia::core::drawing::t_pass& pass = passes[i];
        const VkImageMemoryBarrier draw_into = celosia_glfw::vulkan::barrier(backdrop.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, (uint32_t)pass.level, 1);
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, 0, nullptr, 0, nullptr, 1, &draw_into);

        VkRenderPassBeginInfo info = {};
        info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        info.renderPass = pass.parts.count == 1 ? celosia_glfw::renderer::cover_pass : celosia_glfw::renderer::resume_pass; // what's between them stays
        info.framebuffer = levels[pass.level].framebuffer;
        info.renderArea = celosia_glfw::vulkan::to_vulkan(pass.parts.bounds());
        vkCmdBeginRenderPass(commands, &info, VK_SUBPASS_CONTENTS_INLINE);
        celosia_glfw::renderer::set_viewport(commands, target.width >> pass.level, target.height >> pass.level);
        bind(pass.soften ? soften : halve);
        const VkDescriptorSet sets[2] = { levels[pass.level - 1].set, current_constants };
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, celosia_glfw::renderer::layout, 0, 2, sets, 1, &offsets[copy.soften]);
        for (int k = 0; k < pass.parts.count; k++) {
            const VkRect2D part = celosia_glfw::vulkan::to_vulkan(pass.parts.rects[k]);
            vkCmdSetScissor(commands, 0, 1, &part);
            vkCmdDraw(commands, 3, 1, 0, 0);
        }
        vkCmdEndRenderPass(commands);

        const VkImageMemoryBarrier read = celosia_glfw::vulkan::barrier(backdrop.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, (uint32_t)pass.level, 1);
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &read);
    }
    celosia_glfw::renderer::set_viewport(commands, target.width, target.height); // the frame's, its scissor and texture are set by the next draw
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

void celosia::platform::draw_effect(const t_drawlist*, const t_draw* command) {
    const size_t index = (size_t)(intptr_t)command->data;
    const effects::t_command& effect = effects::commands[index];
    if (effect.copy >= 0)
        copy_frame(core::drawing::copies[effect.copy]);
    const VkCommandBuffer commands = celosia_glfw::effect_renderer::command_buffer;
    bind(shaders + effect.shader->index);
    VkDescriptorSet sets[1 + effects::max_textures] = { current_constants };
    uint32_t count = 1;
    for (const t_texture texture : effect.textures)
        if (texture)
            sets[count++] = *(const VkDescriptorSet*)texture;
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, celosia_glfw::renderer::layout, 1, count, sets, 1, &offsets[index]);
}

t_texture celosia::platform::backdrop_texture() {
    if (!backdrop_wanted) {
        backdrop_wanted = true;
        celosia_glfw::effect_renderer::create_backdrop();
    }
    return backdrop_set ? &backdrop_set : nullptr;
}

static const celosia::ui::t_kept kept(celosia::ui::of_window, backdrop, backdrop_wanted, backdrop_used, levels, backdrop_pool, backdrop_set, constant_buffers, constant_pool);
