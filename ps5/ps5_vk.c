/* ps5_vk.c - see ps5_vk.h. The display surface code follows Cloudiny's totk-ps5-recomp ps5/gfx_window_ps5.c (MIT). */
#include "ps5_vk.h"
#include "ps5_ui.h"
#include "ps5_app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include "ps5_shaders.h"

extern PFN_vkVoidFunction vk_icdGetInstanceProcAddr(VkInstance instance, const char *pName);

#define FRAMES 2
#define MAX_IMAGES 8

#define VK_FUNCS(X) \
    X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceQueueFamilyProperties) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkCreateDevice) X(vkGetDeviceProcAddr) X(vkDestroyInstance) \
    X(vkGetPhysicalDeviceDisplayPropertiesKHR) X(vkGetDisplayModePropertiesKHR) X(vkCreateDisplayPlaneSurfaceKHR) \
    X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR) \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkDestroySurfaceKHR)

#define VK_DEV_FUNCS(X) \
    X(vkGetDeviceQueue) X(vkCreateSwapchainKHR) X(vkGetSwapchainImagesKHR) X(vkAcquireNextImageKHR) X(vkQueuePresentKHR) \
    X(vkCreateImageView) X(vkCreateRenderPass) X(vkCreateFramebuffer) X(vkCreateShaderModule) X(vkDestroyShaderModule) \
    X(vkCreatePipelineLayout) X(vkCreateGraphicsPipelines) X(vkCreateDescriptorSetLayout) X(vkCreateDescriptorPool) \
    X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreateSampler) X(vkCreateImage) X(vkCreateBuffer) \
    X(vkGetImageMemoryRequirements) X(vkGetBufferMemoryRequirements) X(vkAllocateMemory) X(vkBindImageMemory) \
    X(vkBindBufferMemory) X(vkMapMemory) X(vkCreateCommandPool) X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) \
    X(vkEndCommandBuffer) X(vkResetCommandBuffer) X(vkCmdPipelineBarrier) X(vkCmdCopyBufferToImage) X(vkCmdBeginRenderPass) \
    X(vkCmdEndRenderPass) X(vkCmdBindPipeline) X(vkCmdBindDescriptorSets) X(vkCmdPushConstants) X(vkCmdSetViewport) \
    X(vkCmdSetScissor) X(vkCmdDraw) X(vkCmdResetQueryPool) X(vkCmdWriteTimestamp) X(vkCreateQueryPool) \
    X(vkGetQueryPoolResults) X(vkCreateFence) X(vkWaitForFences) X(vkResetFences) X(vkCreateSemaphore) X(vkQueueSubmit) \
    X(vkQueueWaitIdle) X(vkDeviceWaitIdle) X(vkDestroyDevice) X(vkDestroySwapchainKHR)

#define DECL(f) static PFN_##f f;
VK_FUNCS(DECL)
VK_DEV_FUNCS(DECL)
static PFN_vkCreateInstance p_vkCreateInstance;

typedef struct { VkImage img; VkDeviceMemory mem; VkImageView view; int w, h; } texture;
typedef struct { VkBuffer buf; VkDeviceMemory mem; void *map; size_t size; } staging;

static VkInstance inst;
static VkPhysicalDevice gpu;
static VkPhysicalDeviceMemoryProperties memprops;
static VkDevice dev;
static VkQueue queue;
static uint32_t qfam;
static VkSurfaceKHR surface;
static VkSwapchainKHR swapchain;
static VkFormat sc_format;
static VkExtent2D sc_extent;
static uint32_t sc_count;
static VkImage sc_images[MAX_IMAGES];
static VkImageView sc_views[MAX_IMAGES];
static VkFramebuffer sc_fbs[MAX_IMAGES];
static VkSemaphore sem_done[MAX_IMAGES];
static VkRenderPass rpass;
static VkPipelineLayout playout;
static VkPipeline pipeline;
static VkDescriptorSetLayout dsl;
static VkDescriptorPool dpool;
static VkDescriptorSet dset;
static VkSampler sampler;
static VkCommandPool cpool;
static VkCommandBuffer cmd[FRAMES];
static VkFence fence[FRAMES];
static VkSemaphore sem_acquire[FRAMES];
static VkQueryPool qpool;
static float ts_period;
static texture tex_game, tex_ui, tex_back;
static staging st_game[FRAMES], st_ui[FRAMES], st_back;
static int back_pending;
static int frame_index;
static int srgb_out;
static double out_hz;
static uint64_t dev_bytes;
static double gpu_ms;
static int ui_uploaded_once;
static char describe[256];
static int ready;

static const char *format_name(VkFormat f) {
    switch (f) {
    case VK_FORMAT_B8G8R8A8_UNORM: return "B8G8R8A8_UNORM";
    case VK_FORMAT_B8G8R8A8_SRGB: return "B8G8R8A8_SRGB";
    case VK_FORMAT_R8G8B8A8_UNORM: return "R8G8B8A8_UNORM";
    case VK_FORMAT_R8G8B8A8_SRGB: return "R8G8B8A8_SRGB";
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32: return "A2B10G10R10_UNORM";
    default: return "other";
    }
}

static int mem_type(uint32_t bits, VkMemoryPropertyFlags want) {
    for (uint32_t i = 0; i < memprops.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (memprops.memoryTypes[i].propertyFlags & want) == want) return (int)i;
    return -1;
}

static int alloc_mem(VkMemoryRequirements req, VkMemoryPropertyFlags want, VkDeviceMemory *out) {
    int t = mem_type(req.memoryTypeBits, want);
    if (t < 0 && (want & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
        t = mem_type(req.memoryTypeBits, want & ~VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (t < 0) { app_log("vk: no memory type for bits %x want %x", req.memoryTypeBits, want); return 0; }
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, (uint32_t)t };
    VkResult r = vkAllocateMemory(dev, &ai, NULL, out);
    if (r != VK_SUCCESS) { app_log("vk: vkAllocateMemory %llu bytes failed (%d)", (unsigned long long)req.size, r); return 0; }
    dev_bytes += req.size;
    return 1;
}

static int make_texture(texture *t, int w, int h) {
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = VK_FORMAT_R8G8B8A8_UNORM;
    ci.extent = (VkExtent3D){ (uint32_t)w, (uint32_t)h, 1 };
    ci.mipLevels = 1; ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(dev, &ci, NULL, &t->img) != VK_SUCCESS) return 0;
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(dev, t->img, &req);
    if (!alloc_mem(req, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &t->mem)) return 0;
    vkBindImageMemory(dev, t->img, t->mem, 0);
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    vi.image = t->img; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = ci.format;
    vi.subresourceRange = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    if (vkCreateImageView(dev, &vi, NULL, &t->view) != VK_SUCCESS) return 0;
    t->w = w; t->h = h;
    return 1;
}

static int make_staging(staging *s, size_t size) {
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    bi.size = size; bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT; bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(dev, &bi, NULL, &s->buf) != VK_SUCCESS) return 0;
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(dev, s->buf, &req);
    if (!alloc_mem(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &s->mem)) return 0;
    vkBindBufferMemory(dev, s->buf, s->mem, 0);
    if (vkMapMemory(dev, s->mem, 0, VK_WHOLE_SIZE, 0, &s->map) != VK_SUCCESS) return 0;
    s->size = size;
    return 1;
}

static void barrier(VkCommandBuffer cb, VkImage img, VkImageLayout from, VkImageLayout to,
                    VkPipelineStageFlags src_stage, VkAccessFlags src_access, VkPipelineStageFlags dst_stage, VkAccessFlags dst_access) {
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    b.oldLayout = from; b.newLayout = to;
    b.srcAccessMask = src_access; b.dstAccessMask = dst_access;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    vkCmdPipelineBarrier(cb, src_stage, dst_stage, 0, 0, NULL, 0, NULL, 1, &b);
}

/* copies a staging buffer into a texture (rows of w pixels) and leaves it for sampling */
static void upload(VkCommandBuffer cb, staging *s, texture *t, int w, int h, int first) {
    barrier(cb, t->img, first ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    VkBufferImageCopy r = { 0 };
    r.bufferRowLength = (uint32_t)w;
    r.imageSubresource = (VkImageSubresourceLayers){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    r.imageExtent = (VkExtent3D){ (uint32_t)w, (uint32_t)h, 1 };
    vkCmdCopyBufferToImage(cb, s->buf, t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
    barrier(cb, t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
}

static int pick_mode(const VkDisplayModePropertiesKHR *m, uint32_t n, int h) {
    int pick = -1;
    for (uint32_t i = 0; i < n; i++) {
        const VkDisplayModeParametersKHR *p = &m[i].parameters;
        if (h && (int)p->visibleRegion.height != h) continue;
        int is60 = p->refreshRate >= 59000 && p->refreshRate <= 61000;
        if (pick < 0) { pick = (int)i; continue; }
        const VkDisplayModeParametersKHR *q = &m[pick].parameters;
        int q60 = q->refreshRate >= 59000 && q->refreshRate <= 61000;
        if (is60 && !q60) pick = (int)i;
        else if (is60 == q60 && !h && p->visibleRegion.height > q->visibleRegion.height) pick = (int)i;
    }
    return pick;
}

static int make_surface(int want_h) {
    uint32_t n = 1;
    VkDisplayPropertiesKHR disp;
    VkResult r = vkGetPhysicalDeviceDisplayPropertiesKHR(gpu, &n, &disp);
    if (r < 0 || n == 0) { app_log("vk: no display (%d)", r); return 0; }
    uint32_t mc = 32;
    VkDisplayModePropertiesKHR modes[32];
    r = vkGetDisplayModePropertiesKHR(gpu, disp.display, &mc, modes);
    if (r < 0 || mc == 0) { app_log("vk: no display modes (%d)", r); return 0; }
    for (uint32_t i = 0; i < mc; i++)
        app_log("vk: mode %u: %ux%u @ %.3f Hz", i, modes[i].parameters.visibleRegion.width,
                modes[i].parameters.visibleRegion.height, modes[i].parameters.refreshRate / 1000.0);
    int pick = -1;
    if (want_h) pick = pick_mode(modes, mc, want_h);
    static const int pref[3] = { 2160, 1440, 1080 };
    for (int i = 0; i < 3 && pick < 0; i++) pick = pick_mode(modes, mc, pref[i]);
    if (pick < 0) pick = pick_mode(modes, mc, 0);
    const VkDisplayModeParametersKHR *mp = &modes[pick].parameters;
    out_hz = mp->refreshRate / 1000.0;
    VkDisplaySurfaceCreateInfoKHR ci = { VK_STRUCTURE_TYPE_DISPLAY_SURFACE_CREATE_INFO_KHR };
    ci.displayMode = modes[pick].displayMode;
    ci.transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    ci.globalAlpha = 1.0f;
    ci.alphaMode = VK_DISPLAY_PLANE_ALPHA_OPAQUE_BIT_KHR;
    ci.imageExtent = mp->visibleRegion;
    r = vkCreateDisplayPlaneSurfaceKHR(inst, &ci, NULL, &surface);
    if (r != VK_SUCCESS) { app_log("vk: vkCreateDisplayPlaneSurfaceKHR failed (%d)", r); return 0; }
    sc_extent = mp->visibleRegion;
    app_log("vk: display %ux%u @ %.3f Hz", sc_extent.width, sc_extent.height, out_hz);
    return 1;
}

static int make_swapchain(void) {
    VkSurfaceCapabilitiesKHR caps;
    vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &caps);
    uint32_t nf = 32;
    VkSurfaceFormatKHR fmts[32];
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, surface, &nf, fmts);
    int pick = 0;
    for (uint32_t i = 0; i < nf; i++) app_log("vk: surface format %u: %s (%d)", i, format_name(fmts[i].format), fmts[i].format);
    for (uint32_t i = 0; i < nf; i++)
        if (fmts[i].format == VK_FORMAT_B8G8R8A8_UNORM || fmts[i].format == VK_FORMAT_R8G8B8A8_UNORM) { pick = (int)i; break; }
    sc_format = fmts[pick].format;
    srgb_out = sc_format == VK_FORMAT_B8G8R8A8_SRGB || sc_format == VK_FORMAT_R8G8B8A8_SRGB;
    if (caps.currentExtent.width != 0xFFFFFFFFu) sc_extent = caps.currentExtent;
    uint32_t count = caps.minImageCount < 3 ? 3 : caps.minImageCount;
    if (caps.maxImageCount && count > caps.maxImageCount) count = caps.maxImageCount;
    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(caps.supportedCompositeAlpha & alpha))
        for (int b = 1; b <= 8; b <<= 1) if (caps.supportedCompositeAlpha & b) { alpha = (VkCompositeAlphaFlagBitsKHR)b; break; }
    VkSwapchainCreateInfoKHR ci = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    ci.surface = surface;
    ci.minImageCount = count;
    ci.imageFormat = sc_format;
    ci.imageColorSpace = fmts[pick].colorSpace;
    ci.imageExtent = sc_extent;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
    ci.compositeAlpha = alpha;
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    ci.clipped = VK_TRUE;
    VkResult r = vkCreateSwapchainKHR(dev, &ci, NULL, &swapchain);
    if (r != VK_SUCCESS) { app_log("vk: vkCreateSwapchainKHR failed (%d)", r); return 0; }
    sc_count = MAX_IMAGES;
    vkGetSwapchainImagesKHR(dev, swapchain, &sc_count, sc_images);
    app_log("vk: swapchain %ux%u %s, %u images", sc_extent.width, sc_extent.height, format_name(sc_format), sc_count);
    return 1;
}

static int make_pipeline(void) {
    VkAttachmentDescription att = { 0 };
    att.format = sc_format;
    att.samples = VK_SAMPLE_COUNT_1_BIT;
    att.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    att.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    att.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    att.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sub = { 0 };
    sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1; sub.pColorAttachments = &ref;
    VkSubpassDependency dep = { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0 };
    VkRenderPassCreateInfo rp = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    rp.attachmentCount = 1; rp.pAttachments = &att; rp.subpassCount = 1; rp.pSubpasses = &sub;
    rp.dependencyCount = 1; rp.pDependencies = &dep;
    if (vkCreateRenderPass(dev, &rp, NULL, &rpass) != VK_SUCCESS) return 0;

    for (uint32_t i = 0; i < sc_count; i++) {
        VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        vi.image = sc_images[i]; vi.viewType = VK_IMAGE_VIEW_TYPE_2D; vi.format = sc_format;
        vi.subresourceRange = (VkImageSubresourceRange){ VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        if (vkCreateImageView(dev, &vi, NULL, &sc_views[i]) != VK_SUCCESS) return 0;
        VkFramebufferCreateInfo fb = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
        fb.renderPass = rpass; fb.attachmentCount = 1; fb.pAttachments = &sc_views[i];
        fb.width = sc_extent.width; fb.height = sc_extent.height; fb.layers = 1;
        if (vkCreateFramebuffer(dev, &fb, NULL, &sc_fbs[i]) != VK_SUCCESS) return 0;
        VkSemaphoreCreateInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        vkCreateSemaphore(dev, &si, NULL, &sem_done[i]);
    }

    VkDescriptorSetLayoutBinding b[3];
    for (int i = 0; i < 3; i++)
        b[i] = (VkDescriptorSetLayoutBinding){ (uint32_t)i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorSetLayoutCreateInfo dl = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    dl.bindingCount = 3; dl.pBindings = b;
    if (vkCreateDescriptorSetLayout(dev, &dl, NULL, &dsl) != VK_SUCCESS) return 0;
    VkPushConstantRange pcr = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 80 };   /* 68 bytes used */
    VkPipelineLayoutCreateInfo pl = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    pl.setLayoutCount = 1; pl.pSetLayouts = &dsl; pl.pushConstantRangeCount = 1; pl.pPushConstantRanges = &pcr;
    if (vkCreatePipelineLayout(dev, &pl, NULL, &playout) != VK_SUCCESS) return 0;

    VkShaderModule vs, fs;
    VkShaderModuleCreateInfo sm = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    sm.codeSize = sizeof spv_present_vert; sm.pCode = spv_present_vert;
    if (vkCreateShaderModule(dev, &sm, NULL, &vs) != VK_SUCCESS) return 0;
    sm.codeSize = sizeof spv_present_frag; sm.pCode = spv_present_frag;
    if (vkCreateShaderModule(dev, &sm, NULL, &fs) != VK_SUCCESS) return 0;
    VkPipelineShaderStageCreateInfo st[2] = {
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "main", NULL },
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_FRAGMENT_BIT, fs, "main", NULL },
    };
    VkPipelineVertexInputStateCreateInfo vin = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    vp.viewportCount = 1; vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.polygonMode = VK_POLYGON_MODE_FILL; rs.cullMode = VK_CULL_MODE_NONE; rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState cba = { 0 };
    cba.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    cb.attachmentCount = 1; cb.pAttachments = &cba;
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    ds.dynamicStateCount = 2; ds.pDynamicStates = dyn;
    VkGraphicsPipelineCreateInfo gp = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    gp.stageCount = 2; gp.pStages = st;
    gp.pVertexInputState = &vin; gp.pInputAssemblyState = &ia; gp.pViewportState = &vp;
    gp.pRasterizationState = &rs; gp.pMultisampleState = &ms; gp.pColorBlendState = &cb; gp.pDynamicState = &ds;
    gp.layout = playout; gp.renderPass = rpass;
    VkResult r = vkCreateGraphicsPipelines(dev, VK_NULL_HANDLE, 1, &gp, NULL, &pipeline);
    vkDestroyShaderModule(dev, vs, NULL);
    vkDestroyShaderModule(dev, fs, NULL);
    if (r != VK_SUCCESS) { app_log("vk: pipeline failed (%d)", r); return 0; }

    VkSamplerCreateInfo sc = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    sc.magFilter = sc.minFilter = VK_FILTER_LINEAR;
    sc.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sc.addressModeU = sc.addressModeV = sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sc.maxLod = 0.0f;
    if (vkCreateSampler(dev, &sc, NULL, &sampler) != VK_SUCCESS) return 0;
    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 3 };
    VkDescriptorPoolCreateInfo dp = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    dp.maxSets = 1; dp.poolSizeCount = 1; dp.pPoolSizes = &ps;
    if (vkCreateDescriptorPool(dev, &dp, NULL, &dpool) != VK_SUCCESS) return 0;
    VkDescriptorSetAllocateInfo da = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    da.descriptorPool = dpool; da.descriptorSetCount = 1; da.pSetLayouts = &dsl;
    if (vkAllocateDescriptorSets(dev, &da, &dset) != VK_SUCCESS) return 0;
    return 1;
}

static void write_descriptors(void) {
    VkDescriptorImageInfo ii[3] = {
        { sampler, tex_game.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
        { sampler, tex_ui.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
        { sampler, tex_back.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL },
    };
    VkWriteDescriptorSet w[3];
    for (int i = 0; i < 3; i++) {
        w[i] = (VkWriteDescriptorSet){ VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
        w[i].dstSet = dset; w[i].dstBinding = (uint32_t)i; w[i].descriptorCount = 1;
        w[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER; w[i].pImageInfo = &ii[i];
    }
    vkUpdateDescriptorSets(dev, 3, w, 0, NULL);
}

int vkp_init(int want_h) {
    p_vkCreateInstance = (PFN_vkCreateInstance)vk_icdGetInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance");
    if (!p_vkCreateInstance) { app_log("vk: vk_icdGetInstanceProcAddr gave no vkCreateInstance"); return 0; }
    const char *exts[2] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_DISPLAY_EXTENSION_NAME };
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    app.pApplicationName = "VS. Super Mario Bros."; app.pEngineName = "vs-smb-recomp";
    app.apiVersion = VK_API_VERSION_1_1;
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    ici.pApplicationInfo = &app; ici.enabledExtensionCount = 2; ici.ppEnabledExtensionNames = exts;
    VkResult r = p_vkCreateInstance(&ici, NULL, &inst);
    if (r != VK_SUCCESS) { app_log("vk: vkCreateInstance failed (%d)", r); return 0; }
#define LOAD(f) f = (PFN_##f)vk_icdGetInstanceProcAddr(inst, #f); if (!f) { app_log("vk: missing " #f); return 0; }
    VK_FUNCS(LOAD)
    uint32_t n = 1;
    r = vkEnumeratePhysicalDevices(inst, &n, &gpu);
    if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || !n) { app_log("vk: no GPU (%d)", r); return 0; }
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu, &props);
    ts_period = props.limits.timestampPeriod;
    vkGetPhysicalDeviceMemoryProperties(gpu, &memprops);
    app_log("vk: GPU %s (device 0x%04x), Vulkan %u.%u.%u", props.deviceName, props.deviceID,
            VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion), VK_VERSION_PATCH(props.apiVersion));
    if (!make_surface(want_h)) return 0;

    uint32_t nq = 8;
    VkQueueFamilyProperties qf[8];
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &nq, qf);
    qfam = 0;
    for (uint32_t i = 0; i < nq; i++) {
        VkBool32 present = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(gpu, i, surface, &present);
        if ((qf[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) { qfam = i; break; }
    }
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    qci.queueFamilyIndex = qfam; qci.queueCount = 1; qci.pQueuePriorities = &prio;
    const char *dexts[1] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    dci.queueCreateInfoCount = 1; dci.pQueueCreateInfos = &qci;
    dci.enabledExtensionCount = 1; dci.ppEnabledExtensionNames = dexts;
    r = vkCreateDevice(gpu, &dci, NULL, &dev);
    if (r != VK_SUCCESS) { app_log("vk: vkCreateDevice failed (%d)", r); return 0; }
#define LOADD(f) f = (PFN_##f)vkGetDeviceProcAddr(dev, #f); if (!f) { app_log("vk: missing " #f); return 0; }
    VK_DEV_FUNCS(LOADD)
    vkGetDeviceQueue(dev, qfam, 0, &queue);
    if (!make_swapchain() || !make_pipeline()) return 0;

    if (!make_texture(&tex_game, VKP_GAME_W, VKP_GAME_H) || !make_texture(&tex_ui, UI_W, UI_H) ||
        !make_texture(&tex_back, UI_W / 2, UI_H / 2)) return 0;
    for (int i = 0; i < FRAMES; i++)
        if (!make_staging(&st_game[i], (size_t)VKP_GAME_W * VKP_GAME_H * 4) || !make_staging(&st_ui[i], (size_t)UI_W * UI_H * 4)) return 0;
    if (!make_staging(&st_back, (size_t)UI_W / 2 * UI_H / 2 * 4)) return 0;
    write_descriptors();

    VkCommandPoolCreateInfo cp = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    cp.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; cp.queueFamilyIndex = qfam;
    if (vkCreateCommandPool(dev, &cp, NULL, &cpool) != VK_SUCCESS) return 0;
    VkCommandBufferAllocateInfo ca = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    ca.commandPool = cpool; ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ca.commandBufferCount = FRAMES;
    if (vkAllocateCommandBuffers(dev, &ca, cmd) != VK_SUCCESS) return 0;
    for (int i = 0; i < FRAMES; i++) {
        VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, VK_FENCE_CREATE_SIGNALED_BIT };
        vkCreateFence(dev, &fi, NULL, &fence[i]);
        VkSemaphoreCreateInfo si = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        vkCreateSemaphore(dev, &si, NULL, &sem_acquire[i]);
    }
    VkQueryPoolCreateInfo qp = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
    qp.queryType = VK_QUERY_TYPE_TIMESTAMP; qp.queryCount = 2 * FRAMES;
    if (vkCreateQueryPool(dev, &qp, NULL, &qpool) != VK_SUCCESS) qpool = VK_NULL_HANDLE;

    /* first contents: everything black / transparent, all textures in the sampled layout */
    memset(st_game[0].map, 0, st_game[0].size);
    memset(st_ui[0].map, 0, st_ui[0].size);
    memset(st_back.map, 0, st_back.size);
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    vkBeginCommandBuffer(cmd[0], &bi);
    upload(cmd[0], &st_game[0], &tex_game, VKP_GAME_W, VKP_GAME_H, 1);
    upload(cmd[0], &st_ui[0], &tex_ui, UI_W, UI_H, 1);
    upload(cmd[0], &st_back, &tex_back, UI_W / 2, UI_H / 2, 1);
    if (qpool) vkCmdResetQueryPool(cmd[0], qpool, 0, 2 * FRAMES);
    vkEndCommandBuffer(cmd[0]);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.commandBufferCount = 1; si.pCommandBuffers = &cmd[0];
    vkQueueSubmit(queue, 1, &si, VK_NULL_HANDLE);
    vkQueueWaitIdle(queue);

    snprintf(describe, sizeof describe, "%s | %ux%u @ %.2f Hz | %s", props.deviceName, sc_extent.width, sc_extent.height,
             out_hz, format_name(sc_format));
    ready = 1;
    return 1;
}

void vkp_output(int *w, int *h, double *hz) {
    if (w) *w = (int)sc_extent.width;
    if (h) *h = (int)sc_extent.height;
    if (hz) *hz = out_hz;
}

const char *vkp_describe(void) { return describe; }
uint64_t vkp_device_bytes(void) { return dev_bytes; }
double vkp_gpu_ms(void) { return gpu_ms; }

void vkp_set_backdrop(const uint8_t *rgba, int w, int h) {
    if (!ready) return;
    int bw = UI_W / 2, bh = UI_H / 2;
    uint8_t *d = st_back.map;
    for (int y = 0; y < bh; y++)
        for (int x = 0; x < bw; x++) {
            const uint8_t *s = rgba + ((size_t)(y * h / bh) * w + (size_t)(x * w / bw)) * 4;
            memcpy(d + ((size_t)y * bw + x) * 4, s, 4);
        }
    back_pending = 1;
}

int vkp_frame(const uint32_t *game, int gw, int gh, const vkp_params *p, int ui_on) {
    if (!ready) return 0;
    int f = frame_index;
    vkWaitForFences(dev, 1, &fence[f], VK_TRUE, UINT64_MAX);
    if (qpool) {
        uint64_t t[2];
        if (vkGetQueryPoolResults(dev, qpool, (uint32_t)(2 * f), 2, sizeof t, t, sizeof t[0], VK_QUERY_RESULT_64_BIT) == VK_SUCCESS && t[1] > t[0])
            gpu_ms = (double)(t[1] - t[0]) * ts_period / 1e6;
    }
    uint32_t img;
    VkResult r = vkAcquireNextImageKHR(dev, swapchain, UINT64_MAX, sem_acquire[f], VK_NULL_HANDLE, &img);
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { app_log("vk: acquire failed (%d)", r); return 0; }
    vkResetFences(dev, 1, &fence[f]);

    if (gw > VKP_GAME_W) gw = VKP_GAME_W;
    if (gh > VKP_GAME_H) gh = VKP_GAME_H;
    uint32_t *sg = st_game[f].map;
    for (int y = 0; y < gh; y++) memcpy(sg + (size_t)y * VKP_GAME_W, game + (size_t)y * gw, (size_t)gw * 4);
    int ui_up = ui_on && (ui_dirty || !ui_uploaded_once);
    if (ui_up) { memcpy(st_ui[f].map, ui_px, sizeof ui_px); ui_dirty = 0; ui_uploaded_once = 1; }

    VkCommandBuffer cb = cmd[f];
    vkResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
    vkBeginCommandBuffer(cb, &bi);
    if (qpool) {
        vkCmdResetQueryPool(cb, qpool, (uint32_t)(2 * f), 2);
        vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, qpool, (uint32_t)(2 * f));
    }
    upload(cb, &st_game[f], &tex_game, VKP_GAME_W, gh, 0);
    if (ui_up) upload(cb, &st_ui[f], &tex_ui, UI_W, UI_H, 0);
    if (back_pending) { upload(cb, &st_back, &tex_back, UI_W / 2, UI_H / 2, 0); back_pending = 0; }

    VkRenderPassBeginInfo rb = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    rb.renderPass = rpass; rb.framebuffer = sc_fbs[img];
    rb.renderArea.extent = sc_extent;
    vkCmdBeginRenderPass(cb, &rb, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, playout, 0, 1, &dset, 0, NULL);
    VkViewport vp = { 0, 0, (float)sc_extent.width, (float)sc_extent.height, 0, 1 };
    VkRect2D sc = { { 0, 0 }, sc_extent };
    vkCmdSetViewport(cb, 0, 1, &vp);
    vkCmdSetScissor(cb, 0, 1, &sc);
    struct {
        float dst[4], src[4], out_size[2], strength, back_dim;
        int32_t filter_mode, fx, ui_on, back_on, srgb_out;
    } pc;
    memcpy(pc.dst, p->dst, sizeof pc.dst);
    memcpy(pc.src, p->src, sizeof pc.src);
    pc.out_size[0] = (float)sc_extent.width; pc.out_size[1] = (float)sc_extent.height;
    pc.strength = p->strength; pc.back_dim = p->back_dim;
    pc.filter_mode = p->filter_mode; pc.fx = p->fx; pc.ui_on = ui_on; pc.back_on = p->back_on; pc.srgb_out = srgb_out;
    vkCmdPushConstants(cb, playout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, &pc);
    vkCmdDraw(cb, 3, 1, 0, 0);
    vkCmdEndRenderPass(cb);
    if (qpool) vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qpool, (uint32_t)(2 * f + 1));
    vkEndCommandBuffer(cb);

    VkPipelineStageFlags wait = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.waitSemaphoreCount = 1; si.pWaitSemaphores = &sem_acquire[f]; si.pWaitDstStageMask = &wait;
    si.commandBufferCount = 1; si.pCommandBuffers = &cb;
    si.signalSemaphoreCount = 1; si.pSignalSemaphores = &sem_done[img];
    r = vkQueueSubmit(queue, 1, &si, fence[f]);
    if (r != VK_SUCCESS) { app_log("vk: submit failed (%d)", r); return 0; }
    VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &sem_done[img];
    pi.swapchainCount = 1; pi.pSwapchains = &swapchain; pi.pImageIndices = &img;
    r = vkQueuePresentKHR(queue, &pi);
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) { app_log("vk: present failed (%d)", r); return 0; }
    frame_index = (f + 1) % FRAMES;
    return 1;
}

void vkp_shutdown(void) {
    if (dev) vkDeviceWaitIdle(dev);
    ready = 0;
}
