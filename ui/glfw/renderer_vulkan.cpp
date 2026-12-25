#include "../glfw/ui_glfw.h"
#include "shaders/cover_spirv.h"
#include "shaders/place_spirv.h"

// what draws the frames' draw lists, and what every pipeline has in common. all windows share it

static VkShaderModule make_module(const void* code, size_t size) {
    VkShaderModuleCreateInfo info = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    info.codeSize = size;
    info.pCode = (const uint32_t*)code;
    VkShaderModule module;
    return vkCreateShaderModule(celosia_glfw::vulkan::device, &info, nullptr, &module) == VK_SUCCESS ? module : VK_NULL_HANDLE;
}

static VkRenderPass make_pass(VkAttachmentLoadOp load) { // identical but for that, so a pipeline fits all of them
    VkAttachmentDescription attachment = {};
    attachment.format = celosia_glfw::vulkan::frame_format;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = load;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = attachment.finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL; // it's changed outside of them, that's real work for some gpus
    const VkAttachmentReference color = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass = {};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &color;
    VkSubpassDependency dependency = {};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.srcStageMask = dependency.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo info = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    info.attachmentCount = 1;
    info.pAttachments = &attachment;
    info.subpassCount = 1;
    info.pSubpasses = &subpass;
    info.dependencyCount = 1;
    info.pDependencies = &dependency;
    VkRenderPass pass;
    return vkCreateRenderPass(celosia_glfw::vulkan::device, &info, nullptr, &pass) == VK_SUCCESS ? pass : VK_NULL_HANDLE;
}

bool celosia_glfw::renderer::create_passes() {
    if (!clear_pass)
        clear_pass = make_pass(VK_ATTACHMENT_LOAD_OP_CLEAR);
    if (!resume_pass)
        resume_pass = make_pass(VK_ATTACHMENT_LOAD_OP_LOAD);
    if (!cover_pass)
        cover_pass = make_pass(VK_ATTACHMENT_LOAD_OP_DONT_CARE);
    return clear_pass && resume_pass && cover_pass;
}

static VkDescriptorSetLayout make_set_layout(VkDescriptorType type) { // of one that a pixel shader reads
    VkDescriptorSetLayoutBinding binding = {};
    binding.descriptorType = type;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    info.bindingCount = 1;
    info.pBindings = &binding;
    VkDescriptorSetLayout made;
    return vkCreateDescriptorSetLayout(celosia_glfw::vulkan::device, &info, nullptr, &made) == VK_SUCCESS ? made : VK_NULL_HANDLE;
}

struct t_placing { // place.hlsl's
    t_vec2 scale, offset;
};

bool celosia_glfw::renderer::create() {
    VkSamplerCreateInfo smooth = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    smooth.magFilter = smooth.minFilter = VK_FILTER_LINEAR;
    smooth.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    smooth.addressModeU = smooth.addressModeV = smooth.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    smooth.maxAnisotropy = 1.f;
    smooth.maxLod = VK_LOD_CLAMP_NONE;
    if (vkCreateSampler(vulkan::device, &smooth, nullptr, &sampler) != VK_SUCCESS)
        return false;

    texture_layout = make_set_layout(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
    constants_layout = make_set_layout(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC);
    if (!texture_layout || !constants_layout)
        return false;
    const VkDescriptorSetLayout sets[] = { texture_layout, constants_layout, texture_layout, texture_layout }; // what's drawn with, an effect's constants or the batch, an effect's own textures. four are as many as every device has
    const VkPushConstantRange placing = { VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(t_placing) };
    VkPipelineLayoutCreateInfo info = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    info.setLayoutCount = (uint32_t)count(sets);
    info.pSetLayouts = sets;
    info.pushConstantRangeCount = 1;
    info.pPushConstantRanges = &placing;
    return vkCreatePipelineLayout(vulkan::device, &info, nullptr, &layout) == VK_SUCCESS && create_passes();
}

void celosia_glfw::renderer::destroy() {
    if (!vulkan::device)
        return;
    vkDestroyPipelineLayout(vulkan::device, layout, nullptr);
    vkDestroyDescriptorSetLayout(vulkan::device, texture_layout, nullptr);
    vkDestroyDescriptorSetLayout(vulkan::device, constants_layout, nullptr);
    vkDestroySampler(vulkan::device, sampler, nullptr);
    for (VkRenderPass* pass : { &clear_pass, &resume_pass, &cover_pass }) {
        vkDestroyRenderPass(vulkan::device, *pass, nullptr);
        *pass = VK_NULL_HANDLE;
    }
    layout = VK_NULL_HANDLE;
    texture_layout = constants_layout = VK_NULL_HANDLE;
    sampler = VK_NULL_HANDLE;
}

static VkResult make_pipeline(VkRenderPass pass, VkShaderModule vertex, VkShaderModule pixel, bool blend, bool covers, VkPipeline* out) {
    VkPipelineShaderStageCreateInfo stages[2] = { { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO }, { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO } };
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = pixel;
    stages[0].pName = stages[1].pName = "main";

    const VkVertexInputBindingDescription binding = { 0, sizeof(t_vertex), VK_VERTEX_INPUT_RATE_VERTEX };
    const VkVertexInputAttributeDescription parts[] = {
        { 0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(t_vertex, pos) },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(t_vertex, uv) },
        { 2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(t_vertex, color) },
    };
    VkPipelineVertexInputStateCreateInfo vertices = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    if (!covers) { // that shader makes up its own
        vertices.vertexBindingDescriptionCount = 1;
        vertices.pVertexBindingDescriptions = &binding;
        vertices.vertexAttributeDescriptionCount = (uint32_t)count(parts);
        vertices.pVertexAttributeDescriptions = parts;
    }
    VkPipelineInputAssemblyStateCreateInfo triangles = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    triangles.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    viewport.viewportCount = viewport.scissorCount = 1;
    const VkDynamicState changing[] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    dynamic.dynamicStateCount = (uint32_t)count(changing);
    dynamic.pDynamicStates = changing;

    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1.f;
    VkPipelineMultisampleStateCreateInfo samples = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState blending = {};
    blending.blendEnable = blend; // or the shader's output replaces what's there
    blending.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; // leaves pre-multiplied colors, which the window is shown with
    blending.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blending.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blending.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blending.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo colors = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    colors.attachmentCount = 1;
    colors.pAttachments = &blending;

    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertices;
    info.pInputAssemblyState = &triangles;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pColorBlendState = &colors;
    info.pDynamicState = &dynamic;
    info.layout = celosia_glfw::renderer::layout;
    info.renderPass = pass;
    return vkCreateGraphicsPipelines(celosia_glfw::vulkan::device, VK_NULL_HANDLE, 1, &info, nullptr, out);
}

VkResult celosia_glfw::renderer::create_pipeline(VkPipeline* out, const void* pixel_code, size_t size, bool blend, bool covers) {
    const VkShaderModule vertex = covers ? make_module(cover_spirv, sizeof(cover_spirv)) : make_module(place_spirv, sizeof(place_spirv));
    const VkShaderModule pixel = make_module(pixel_code, size);
    const VkResult result = vertex && pixel ? make_pipeline(covers ? cover_pass : resume_pass, vertex, pixel, blend, covers, out) : VK_ERROR_OUT_OF_HOST_MEMORY;
    vkDestroyShaderModule(vulkan::device, vertex, nullptr); // the pipeline doesn't need them anymore
    vkDestroyShaderModule(vulkan::device, pixel, nullptr);
    return result;
}

VkDescriptorSet celosia_glfw::renderer::create_texture_set(VkDescriptorPool pool, VkImageView view) {
    VkDescriptorSetAllocateInfo info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    info.descriptorPool = pool;
    info.descriptorSetCount = 1;
    info.pSetLayouts = &texture_layout;
    VkDescriptorSet set;
    if (vkAllocateDescriptorSets(vulkan::device, &info, &set) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    const VkDescriptorImageInfo image = { sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    write.dstSet = set;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(vulkan::device, 1, &write, 0, nullptr);
    return set;
}

static bool upload(const t_draw_data& data, celosia_glfw::renderer::t_geometry& to) { // all lists behind each other
    const VkDeviceSize vertices = data.vertices * sizeof(t_vertex), indices = data.indices * sizeof(t_index);
    // with room to grow, so that a frame with a little more in it doesn't need another one
    if (to.vertices.size < vertices && !to.vertices.replace(vertices + 5000 * sizeof(t_vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) ||
        to.indices.size < indices && !to.indices.replace(indices + 10000 * sizeof(t_index), VK_BUFFER_USAGE_INDEX_BUFFER_BIT))
        return false;
    unsigned char* vertex = to.vertices.mapped;
    unsigned char* index = to.indices.mapped;
    const auto copy = [](unsigned char*& to, const void* from, size_t size) {
        if (size > 0)
            memcpy(to, from, size);
        to += size;
    };
    for (const t_drawlist* list : data.lists) {
        copy(vertex, list->vertices.data(), list->vertices.size() * sizeof(t_vertex));
        copy(index, list->indices.data(), list->indices.size() * sizeof(t_index));
    }
    return true;
}

void celosia_glfw::renderer::set_viewport(VkCommandBuffer commands, uint32_t width, uint32_t height) {
    const VkViewport viewport = { 0.f, 0.f, (float)width, (float)height, 0.f, 1.f };
    vkCmdSetViewport(commands, 0, 1, &viewport);
}

bool celosia_glfw::renderer::draw(const t_draw_data& data, VkCommandBuffer commands, t_geometry& geometry, VkPipeline pipeline, VkDescriptorSet constants) {
    if (!upload(data, geometry))
        return false;
    const auto begin = [&](bool all) { // or only what an effect changes, an app's own drawing may have changed any of it
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        const uint32_t batch = 0; // it's at the front
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 1, 1, &constants, 1, &batch);
        if (!all)
            return;
        if (data.vertices > 0) {
            const VkDeviceSize start = 0;
            vkCmdBindVertexBuffers(commands, 0, 1, &geometry.vertices.buffer, &start);
            vkCmdBindIndexBuffer(commands, geometry.indices.buffer, 0, sizeof(t_index) == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
        }
        set_viewport(commands, (uint32_t)(data.size.x * data.scale.x), (uint32_t)(data.size.y * data.scale.y));
        const t_placing placing = { t_vec2(2.f / data.size.x, 2.f / data.size.y), t_vec2(-1.f, -1.f) };
        vkCmdPushConstants(commands, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(placing), &placing);
    };
    begin(true);
    bool effects_only = true; // since then
    VkDescriptorSet bound = VK_NULL_HANDLE; // most steps have the texture of the one before
    for (const celosia::core::drawing::t_step& step : celosia::core::drawing::steps) {
        if (step.callback) {
            if (step.callback->callback != reset_drawing) {
                step.callback->callback(step.list, step.callback);
                effects_only &= step.callback->callback == celosia::platform::draw_effect;
            }
            else {
                begin(!effects_only);
                effects_only = true;
            }
            bound = VK_NULL_HANDLE; // it can have been anything
            continue;
        }
        const VkDescriptorSet set = *(const VkDescriptorSet*)step.texture; // that's what a t_texture is here, see textures_vulkan.cpp
        if (!set)
            continue;
        const VkRect2D clip = { { step.x, step.y }, { (uint32_t)step.w, (uint32_t)step.h } };
        vkCmdSetScissor(commands, 0, 1, &clip);
        if (set != bound)
            vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &set, 0, nullptr);
        bound = set;
        vkCmdDrawIndexed(commands, step.count, 1, step.first, (int32_t)step.vertex, 0);
    }
    return true;
}
