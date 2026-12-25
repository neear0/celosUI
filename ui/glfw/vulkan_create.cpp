#include "../glfw/ui_glfw.h"

// the vulkan device all windows share and the memory on it, window_vulkan.cpp has what each has of its own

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

VkImageMemoryBarrier celosia_glfw::vulkan::barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src_access, VkAccessFlags dst_access, uint32_t level, uint32_t level_count) {
    VkImageMemoryBarrier b = {};
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.srcAccessMask = src_access;
    b.dstAccessMask = dst_access;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, level, level_count, 0, 1 };
    return b;
}

bool celosia_glfw::vulkan::t_image::create(int width, int height, VkFormat format, VkImageUsageFlags usage, uint32_t levels) {
    VkImageCreateInfo info = {};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = { (uint32_t)width, (uint32_t)height, 1 };
    info.mipLevels = levels;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(device, &info, nullptr, &image) != VK_SUCCESS)
        return false;

    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(device, image, &requirements);
    VkMemoryAllocateInfo allocation = {};
    allocation.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocation.allocationSize = requirements.size;
    for (const VkMemoryPropertyFlags properties : { (VkMemoryPropertyFlags)VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, (VkMemoryPropertyFlags)0 }) { // any other does when that's full
        allocation.memoryTypeIndex = memory_type(requirements.memoryTypeBits, properties);
        if (allocation.memoryTypeIndex != (uint32_t)-1 && vkAllocateMemory(device, &allocation, nullptr, &memory) == VK_SUCCESS)
            break;
    }
    if (!memory || vkBindImageMemory(device, image, memory, 0) != VK_SUCCESS)
        return false;

    VkImageViewCreateInfo looks = {};
    looks.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    looks.image = image;
    looks.viewType = VK_IMAGE_VIEW_TYPE_2D;
    looks.format = format;
    if (format == VK_FORMAT_R8_UNORM)
        looks.components = { VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_R };
    looks.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1 };
    return vkCreateImageView(device, &looks, nullptr, &view) == VK_SUCCESS;
}

void celosia_glfw::vulkan::t_image::destroy() {
    if (view) vkDestroyImageView(device, view, nullptr);
    if (image) vkDestroyImage(device, image, nullptr);
    if (memory) vkFreeMemory(device, memory, nullptr);
    *this = {};
}

bool celosia_glfw::vulkan::t_mapped::create(VkDeviceSize bytes, VkBufferUsageFlags usage) {
    VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    info.size = bytes;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(device, &info, nullptr, &buffer) != VK_SUCCESS) {
        buffer = VK_NULL_HANDLE;
        return false;
    }
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, buffer, &requirements);
    VkMemoryAllocateInfo allocation = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = memory_type(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT); // there's always one
    if (vkAllocateMemory(device, &allocation, nullptr, &memory) != VK_SUCCESS)
        memory = VK_NULL_HANDLE;
    if (!memory || vkBindBufferMemory(device, buffer, memory, 0) != VK_SUCCESS || vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, (void**)&mapped) != VK_SUCCESS) {
        destroy();
        return false;
    }
    size = bytes;
    return true;
}

bool celosia_glfw::vulkan::t_mapped::replace(VkDeviceSize bytes, VkBufferUsageFlags usage) {
    destroy();
    return create(bytes, usage);
}

void celosia_glfw::vulkan::t_mapped::destroy() {
    if (buffer) vkDestroyBuffer(device, buffer, nullptr);
    if (memory) vkFreeMemory(device, memory, nullptr); // unmaps it too
    buffer = VK_NULL_HANDLE;
    memory = VK_NULL_HANDLE;
    mapped = nullptr;
    size = 0;
}

static bool release_told = false; // the instance has what's needed for has.release, one for each name of it
static bool release_told_ext = false;

static bool has_extension(const std::vector<VkExtensionProperties>& properties, const char* extension) {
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

    std::vector<const char*> extensions;
    for (uint32_t i = 0; i < glfw_extension_count; i++)
        extensions.push_back(glfw_extensions[i]);

    uint32_t properties_count;
    std::vector<VkExtensionProperties> properties;
    vkEnumerateInstanceExtensionProperties(nullptr, &properties_count, nullptr);
    properties.resize(properties_count);
    celosia_glfw::vulkan::check_result(vkEnumerateInstanceExtensionProperties(nullptr, &properties_count, properties.data()));

    VkInstanceCreateInfo create_info = {};
    create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    if (has_extension(properties, VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME))
        extensions.push_back(VK_KHR_GET_PHYSICAL_DEVICE_PROPERTIES_2_EXTENSION_NAME);
    if (has_extension(properties, VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {
        extensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        create_info.flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
    release_told = release_told_ext = false;
    if (windowed && has_extension(properties, VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME)) {
        release_told = has_extension(properties, "VK_KHR_surface_maintenance1");
        release_told_ext = has_extension(properties, VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
        if (release_told || release_told_ext)
            extensions.push_back(VK_KHR_GET_SURFACE_CAPABILITIES_2_EXTENSION_NAME);
        if (release_told)
            extensions.push_back("VK_KHR_surface_maintenance1");
        if (release_told_ext)
            extensions.push_back(VK_EXT_SURFACE_MAINTENANCE_1_EXTENSION_NAME);
    }
    create_info.enabledExtensionCount = (uint32_t)extensions.size();
    create_info.ppEnabledExtensionNames = extensions.data();

    if (vkCreateInstance(&create_info, nullptr, &celosia_glfw::vulkan::instance) != VK_SUCCESS)
        return false;
    volkLoadInstance(celosia_glfw::vulkan::instance);
    return true;
}

static uint32_t draw_queue_family(VkPhysicalDevice gpu, VkSurfaceKHR surface) { // a queue that can draw and present to the window (surface null: only draw), -1 if the gpu has none
    uint32_t count;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
    std::vector<VkQueueFamilyProperties> queues;
    queues.resize(count);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, queues.data());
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
    std::vector<VkPhysicalDevice> gpus;
    gpus.resize(gpu_count);
    if (gpu_count == 0 || vkEnumeratePhysicalDevices(celosia_glfw::vulkan::instance, &gpu_count, gpus.data()) < 0)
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
        celosia::platform::gpu_name = properties.deviceName;
        if (!software)
            break;
    }
    return celosia_glfw::vulkan::physical_device != VK_NULL_HANDLE;
}

static bool create_logical_device(bool windowed) {
    using celosia_glfw::vulkan::has;
    std::vector<const char*> device_extensions;
    if (windowed)
        device_extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);

    uint32_t properties_count;
    std::vector<VkExtensionProperties> properties;
    vkEnumerateDeviceExtensionProperties(celosia_glfw::vulkan::physical_device, nullptr, &properties_count, nullptr);
    properties.resize(properties_count);
    vkEnumerateDeviceExtensionProperties(celosia_glfw::vulkan::physical_device, nullptr, &properties_count, properties.data());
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
    has = {};
    if (windowed && celosia::platform::low_latency && vkGetPhysicalDeviceFeatures2KHR && has_extension(properties, VK_KHR_PRESENT_ID_EXTENSION_NAME) && has_extension(properties, VK_KHR_PRESENT_WAIT_EXTENSION_NAME)) {
        VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &present_id };
        vkGetPhysicalDeviceFeatures2KHR(celosia_glfw::vulkan::physical_device, &features);
        has.wait = present_id.presentId && present_wait.presentWait;
    }
    if (has.wait) {
        device_extensions.push_back(VK_KHR_PRESENT_ID_EXTENSION_NAME);
        device_extensions.push_back(VK_KHR_PRESENT_WAIT_EXTENSION_NAME);
        create_info.pNext = &present_id;
    }
    const char* const release = release_told && has_extension(properties, "VK_KHR_swapchain_maintenance1") ? "VK_KHR_swapchain_maintenance1" :
        release_told_ext && has_extension(properties, VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME) ? VK_EXT_SWAPCHAIN_MAINTENANCE_1_EXTENSION_NAME : nullptr;
    VkPhysicalDeviceSwapchainMaintenance1FeaturesEXT maintenance = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SWAPCHAIN_MAINTENANCE_1_FEATURES_EXT };
    if (release && vkGetPhysicalDeviceFeatures2KHR) {
        VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &maintenance };
        vkGetPhysicalDeviceFeatures2KHR(celosia_glfw::vulkan::physical_device, &features);
        has.release = maintenance.swapchainMaintenance1;
    }
    if (has.release) {
        device_extensions.push_back(release);
        maintenance.pNext = (void*)create_info.pNext;
        create_info.pNext = &maintenance;
    }
    has.regions = windowed && has_extension(properties, VK_KHR_INCREMENTAL_PRESENT_EXTENSION_NAME);
    if (has.regions)
        device_extensions.push_back(VK_KHR_INCREMENTAL_PRESENT_EXTENSION_NAME);
    create_info.enabledExtensionCount = (uint32_t)device_extensions.size();
    create_info.ppEnabledExtensionNames = device_extensions.data();
    if (vkCreateDevice(celosia_glfw::vulkan::physical_device, &create_info, nullptr, &celosia_glfw::vulkan::device) != VK_SUCCESS)
        return false;
    volkLoadDevice(celosia_glfw::vulkan::device);
    vkGetDeviceQueue(celosia_glfw::vulkan::device, celosia_glfw::vulkan::queue_family, 0, &celosia_glfw::vulkan::queue);
    return true;
}

bool celosia_glfw::vulkan::create_surface(GLFWwindow* window) {
    if (target.surface)
        return true;
    if (glfwCreateWindowSurface(instance, window, nullptr, &target.surface) == VK_SUCCESS)
        return true;
    target.surface = VK_NULL_HANDLE;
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
    if (!select_physical_device(target.surface)) {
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
