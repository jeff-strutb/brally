/* ov_vulkan.c: the pause screen's overlay in Vulkan (overlay.h), for both
 * games' Vulkan renderers (Top Gear Rally's rdr_vulkan.c, Boss Rally's
 * brr_vulkan.c): each, while the screen is open, records this into its frame's
 * command buffer in place of its blit to the swapchain image, then submits and
 * presents as it always does.  The passes are ov_metal.m's: once an opening
 * the picture shrunk (each small pixel the mean of the k x k under it, Top Gear
 * Rally's with the VI's square-root gamma) and blurred across and down at half
 * float; every picture the blur grown over the picture's place, darkened, black
 * round it, and the panel (uploaded when it changes) over it, by its alpha.
 * The shaders are ov_shaders/ (ov_vk_spv.h). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#include "overlay.h"
#include "ov_vulkan.h"
#include "ov_vk_spv.h"

typedef struct { float r[4], uv[4]; int32_t a[4]; float w0[4], w1[4]; } OvPush;

/* The state is each device's: each game's Vulkan renderer has its own device
   (Top Gear Rally's and Boss Rally's), and the screen is shown by whichever game
   it holds; D is the one being recorded for */
typedef struct OvDev {
    VkDevice dev;
    VkPhysicalDevice phys;
    VkRenderPass small_pass, final_pass;
    VkFormat final_fmt;
    VkImageLayout final_layout;
    VkDescriptorSetLayout dsl;
    VkPipelineLayout lay;
    VkPipeline shrink, blur, grow, panel;
    VkSampler nearest, linear;
    VkDescriptorPool pool;
    /* each image's set and sampler fixed (a set a recorded command buffer uses is
       not written again until that buffer is done): A read by texel (blur) and
       bilinear (grow), B by texel */
    VkDescriptorSet set_scene, set_a, set_a_lin, set_b, set_panel;
    VkImageView scene_view;
    struct { VkImage img; VkDeviceMemory mem; VkImageView view; VkFramebuffer fb; } a, b;
    int sw, sh;
    VkImage pimg;
    VkDeviceMemory pmem;
    VkImageView pview;
    VkBuffer stage;
    VkDeviceMemory stage_mem;
    void *stage_map;
    int pw, ph, psharp;
    unsigned cap_gen, panel_gen;
    int have, ok;
    /* a check: RM_PAUSE_SHOTS=DIR, the picture drawn a second time into an image
       of our own (its pass the same but for the layout it leaves: compatible, the
       same pipelines), copied to a buffer, written as DIR/pause_NNN.png at the
       next record (the renderer has waited for the frame by then) */
    VkRenderPass shot_pass;
    VkImage shot_img;
    VkDeviceMemory shot_mem;
    VkImageView shot_view;
    VkFramebuffer shot_fb;
    VkBuffer shot_buf;
    VkDeviceMemory shot_buf_mem;
    void *shot_map;
    int shot_w, shot_h, shot_pending, shot_bgra;
    unsigned shot_gen;
} OvDev;

static OvDev s_devs[2], *D;

int brr_png_write(const char *path, const uint8_t *px, int w, int h, int stride, int order);   /* brr_png.h */

/* this device's state (a new one starts empty); NULL with no room */
static OvDev *dev_state(VkDevice dev)
{
    int i;
    for (i = 0; i < 2; i++)
        if (s_devs[i].dev == dev)
            return &s_devs[i];
    for (i = 0; i < 2; i++)
        if (!s_devs[i].dev) {
            memset(&s_devs[i], 0, sizeof s_devs[i]);
            s_devs[i].psharp = -1;
            s_devs[i].cap_gen = s_devs[i].panel_gen = s_devs[i].shot_gen = ~0u;
            return &s_devs[i];
        }
    return NULL;
}

static uint32_t mem_type(uint32_t bits, VkMemoryPropertyFlags want)
{
    VkPhysicalDeviceMemoryProperties mp;
    uint32_t i;
    vkGetPhysicalDeviceMemoryProperties(D->phys, &mp);
    for (i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want)
            return i;
    return UINT32_MAX;
}

static VkShaderModule module(const uint32_t *code, size_t n)
{
    VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    VkShaderModule m = VK_NULL_HANDLE;
    ci.codeSize = n;
    ci.pCode = code;
    vkCreateShaderModule(D->dev, &ci, NULL, &m);
    return m;
}

static VkRenderPass make_pass(VkFormat fmt, int final, VkImageLayout final_layout)
{
    VkAttachmentDescription at;
    VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sp;
    VkSubpassDependency dep[2];
    VkRenderPassCreateInfo ci = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkRenderPass p = VK_NULL_HANDLE;
    memset(&at, 0, sizeof at);
    memset(&sp, 0, sizeof sp);
    memset(dep, 0, sizeof dep);
    at.format = fmt;
    at.samples = VK_SAMPLE_COUNT_1_BIT;
    at.loadOp = final ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    at.finalLayout = final ? final_layout : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.colorAttachmentCount = 1;
    sp.pColorAttachments = &ref;
    /* before: what the pass samples was written (a small picture, the renderer's frame);
       after: a small picture is sampled by the next */
    dep[0].srcSubpass = VK_SUBPASS_EXTERNAL;
    dep[0].dstSubpass = 0;
    dep[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
    dep[0].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    dep[0].dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dep[1].srcSubpass = 0;
    dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dep[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep[1].dstStageMask = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    dep[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dep[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    ci.attachmentCount = 1;
    ci.pAttachments = &at;
    ci.subpassCount = 1;
    ci.pSubpasses = &sp;
    ci.dependencyCount = 2;
    ci.pDependencies = dep;
    vkCreateRenderPass(D->dev, &ci, NULL, &p);
    return p;
}

static VkPipeline make_pipe(VkRenderPass pass, const uint32_t *fs, size_t fsn, int blend)
{
    VkShaderModule vm = module(k_ov_quad_vert, sizeof k_ov_quad_vert), fm = module(fs, fsn);
    VkPipelineShaderStageCreateInfo st[2];
    VkPipelineVertexInputStateCreateInfo vi = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState ba;
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo ci = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkPipeline p = VK_NULL_HANDLE;
    memset(st, 0, sizeof st);
    st[0].sType = st[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    st[0].module = vm;
    st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    st[1].module = fm;
    st[1].pName = "main";
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.lineWidth = 1.0f;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    memset(&ba, 0, sizeof ba);
    ba.colorWriteMask = 0xF;
    if (blend) {
        ba.blendEnable = VK_TRUE;
        ba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
        ba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        ba.colorBlendOp = VK_BLEND_OP_ADD;
        ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        ba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        ba.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    cb.attachmentCount = 1;
    cb.pAttachments = &ba;
    ds.dynamicStateCount = 2;
    ds.pDynamicStates = dyn;
    ci.stageCount = 2;
    ci.pStages = st;
    ci.pVertexInputState = &vi;
    ci.pInputAssemblyState = &ia;
    ci.pViewportState = &vp;
    ci.pRasterizationState = &rs;
    ci.pMultisampleState = &ms;
    ci.pColorBlendState = &cb;
    ci.pDynamicState = &ds;
    ci.layout = D->lay;
    ci.renderPass = pass;
    vkCreateGraphicsPipelines(D->dev, VK_NULL_HANDLE, 1, &ci, NULL, &p);
    vkDestroyShaderModule(D->dev, vm, NULL);
    vkDestroyShaderModule(D->dev, fm, NULL);
    return p;
}

static int init(const RmOvVk *c)
{
    VkDescriptorSetLayoutBinding b;
    VkDescriptorSetLayoutCreateInfo dl = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPushConstantRange pr;
    VkPipelineLayoutCreateInfo pl = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkSamplerCreateInfo sc = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 5 };
    VkDescriptorPoolCreateInfo pc = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetAllocateInfo da = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorSetLayout l5[5];
    VkDescriptorSet sets[5];
    if (!(D = dev_state(c->dev)))
        return 0;
    if (D->ok)
        return 1;
    D->dev = c->dev;
    D->phys = c->phys;
    memset(&b, 0, sizeof b);
    b.binding = 0;
    b.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    b.descriptorCount = 1;
    b.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    dl.bindingCount = 1;
    dl.pBindings = &b;
    if (vkCreateDescriptorSetLayout(D->dev, &dl, NULL, &D->dsl) != VK_SUCCESS)
        return 0;
    pr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pr.offset = 0;
    pr.size = sizeof(OvPush);
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &D->dsl;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &pr;
    if (vkCreatePipelineLayout(D->dev, &pl, NULL, &D->lay) != VK_SUCCESS)
        return 0;
    sc.magFilter = sc.minFilter = VK_FILTER_NEAREST;
    sc.addressModeU = sc.addressModeV = sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sc.maxLod = 0;
    vkCreateSampler(D->dev, &sc, NULL, &D->nearest);
    sc.magFilter = sc.minFilter = VK_FILTER_LINEAR;
    vkCreateSampler(D->dev, &sc, NULL, &D->linear);
    pc.maxSets = 5;
    pc.poolSizeCount = 1;
    pc.pPoolSizes = &ps;
    if (vkCreateDescriptorPool(D->dev, &pc, NULL, &D->pool) != VK_SUCCESS)
        return 0;
    l5[0] = l5[1] = l5[2] = l5[3] = l5[4] = D->dsl;
    da.descriptorPool = D->pool;
    da.descriptorSetCount = 5;
    da.pSetLayouts = l5;
    if (vkAllocateDescriptorSets(D->dev, &da, sets) != VK_SUCCESS)
        return 0;
    D->set_scene = sets[0];
    D->set_a = sets[1];
    D->set_b = sets[2];
    D->set_panel = sets[3];
    D->set_a_lin = sets[4];
    D->small_pass = make_pass(VK_FORMAT_R16G16B16A16_SFLOAT, 0, VK_IMAGE_LAYOUT_UNDEFINED);
    D->shrink = make_pipe(D->small_pass, k_ov_shrink_frag, sizeof k_ov_shrink_frag, 0);
    D->blur = make_pipe(D->small_pass, k_ov_blur_frag, sizeof k_ov_blur_frag, 0);
    D->ok = D->small_pass && D->shrink && D->blur && D->nearest && D->linear;
    return D->ok;
}

static void set_image(VkDescriptorSet set, VkImageView view, VkSampler smp)
{
    VkDescriptorImageInfo ii;
    VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    ii.sampler = smp;
    ii.imageView = view;
    ii.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    w.dstSet = set;
    w.dstBinding = 0;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    w.pImageInfo = &ii;
    vkUpdateDescriptorSets(D->dev, 1, &w, 0, NULL);
}

static int make_image(int w, int h, VkFormat fmt, VkImageUsageFlags usage, VkImage *img, VkDeviceMemory *mem,
                      VkImageView *view)
{
    VkImageCreateInfo ci = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    VkMemoryRequirements mr;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkImageViewCreateInfo vc = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = fmt;
    ci.extent.width = (uint32_t)w;
    ci.extent.height = (uint32_t)h;
    ci.extent.depth = 1;
    ci.mipLevels = 1;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = usage;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(D->dev, &ci, NULL, img) != VK_SUCCESS)
        return 0;
    vkGetImageMemoryRequirements(D->dev, *img, &mr);
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(D->dev, &ai, NULL, mem) != VK_SUCCESS)
        return 0;
    vkBindImageMemory(D->dev, *img, *mem, 0);
    vc.image = *img;
    vc.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vc.format = fmt;
    vc.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    vc.subresourceRange.levelCount = 1;
    vc.subresourceRange.layerCount = 1;
    return vkCreateImageView(D->dev, &vc, NULL, view) == VK_SUCCESS;
}

static void small_destroy(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        __typeof__(D->a) *t = i ? &D->b : &D->a;
        if (t->fb)
            vkDestroyFramebuffer(D->dev, t->fb, NULL);
        if (t->view)
            vkDestroyImageView(D->dev, t->view, NULL);
        if (t->img)
            vkDestroyImage(D->dev, t->img, NULL);
        if (t->mem)
            vkFreeMemory(D->dev, t->mem, NULL);
        memset(t, 0, sizeof *t);
    }
}

/* the two small pictures at sw x sh (the renderer waited for its last frame
   before recording this one: nothing in flight uses the old) */
static int small_targets(int sw, int sh)
{
    int i;
    if (D->a.img && sw == D->sw && sh == D->sh)
        return 1;
    small_destroy();
    for (i = 0; i < 2; i++) {
        __typeof__(D->a) *t = i ? &D->b : &D->a;
        VkFramebufferCreateInfo fc = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
        if (!make_image(sw, sh, VK_FORMAT_R16G16B16A16_SFLOAT,
                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, &t->img, &t->mem, &t->view))
            return 0;
        fc.renderPass = D->small_pass;
        fc.attachmentCount = 1;
        fc.pAttachments = &t->view;
        fc.width = (uint32_t)sw;
        fc.height = (uint32_t)sh;
        fc.layers = 1;
        if (vkCreateFramebuffer(D->dev, &fc, NULL, &t->fb) != VK_SUCCESS)
            return 0;
    }
    set_image(D->set_a, D->a.view, D->nearest);
    set_image(D->set_a_lin, D->a.view, D->linear);
    set_image(D->set_b, D->b.view, D->nearest);
    D->sw = sw;
    D->sh = sh;
    return 1;
}

/* the panel's image and its staging buffer, at pw x ph */
static int panel_image(int pw, int ph)
{
    VkBufferCreateInfo bc = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryRequirements mr;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    if (D->pimg && pw == D->pw && ph == D->ph)
        return 1;
    if (D->pview)
        vkDestroyImageView(D->dev, D->pview, NULL);
    if (D->pimg)
        vkDestroyImage(D->dev, D->pimg, NULL);
    if (D->pmem)
        vkFreeMemory(D->dev, D->pmem, NULL);
    if (D->stage) {
        vkUnmapMemory(D->dev, D->stage_mem);
        vkDestroyBuffer(D->dev, D->stage, NULL);
        vkFreeMemory(D->dev, D->stage_mem, NULL);
    }
    D->pview = VK_NULL_HANDLE;
    D->pimg = VK_NULL_HANDLE;
    D->pmem = VK_NULL_HANDLE;
    D->stage = VK_NULL_HANDLE;
    if (!make_image(pw, ph, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                    &D->pimg, &D->pmem, &D->pview))
        return 0;
    bc.size = (VkDeviceSize)pw * ph * 4;
    bc.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    if (vkCreateBuffer(D->dev, &bc, NULL, &D->stage) != VK_SUCCESS)
        return 0;
    vkGetBufferMemoryRequirements(D->dev, D->stage, &mr);
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = mem_type(mr.memoryTypeBits,
                                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(D->dev, &ai, NULL, &D->stage_mem) != VK_SUCCESS)
        return 0;
    vkBindBufferMemory(D->dev, D->stage, D->stage_mem, 0);
    vkMapMemory(D->dev, D->stage_mem, 0, bc.size, 0, &D->stage_map);
    D->pw = pw;
    D->ph = ph;
    D->psharp = -1;
    return 1;
}

static void image_barrier(VkCommandBuffer cmd, VkImage img, VkImageLayout from, VkImageLayout to,
                          VkAccessFlags sa, VkAccessFlags da, VkPipelineStageFlags ss, VkPipelineStageFlags ds)
{
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.layerCount = 1;
    b.srcAccessMask = sa;
    b.dstAccessMask = da;
    vkCmdPipelineBarrier(cmd, ss, ds, 0, 0, NULL, 0, NULL, 1, &b);
}

static int shot_targets(VkFormat fmt, int w, int h)
{
    VkFramebufferCreateInfo fc = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkBufferCreateInfo bc = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryRequirements mr;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    if (D->shot_img && w == D->shot_w && h == D->shot_h)
        return 1;
    if (D->shot_img)
        return 0;                       /* (one size a run: a check's window does not change) */
    if (!D->shot_pass)
        D->shot_pass = make_pass(fmt, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    if (!make_image(w, h, fmt, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, &D->shot_img,
                    &D->shot_mem, &D->shot_view))
        return 0;
    fc.renderPass = D->shot_pass;
    fc.attachmentCount = 1;
    fc.pAttachments = &D->shot_view;
    fc.width = (uint32_t)w;
    fc.height = (uint32_t)h;
    fc.layers = 1;
    if (vkCreateFramebuffer(D->dev, &fc, NULL, &D->shot_fb) != VK_SUCCESS)
        return 0;
    bc.size = (VkDeviceSize)w * h * 4;
    bc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (vkCreateBuffer(D->dev, &bc, NULL, &D->shot_buf) != VK_SUCCESS)
        return 0;
    vkGetBufferMemoryRequirements(D->dev, D->shot_buf, &mr);
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = mem_type(mr.memoryTypeBits,
                                  VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX || vkAllocateMemory(D->dev, &ai, NULL, &D->shot_buf_mem) != VK_SUCCESS)
        return 0;
    vkBindBufferMemory(D->dev, D->shot_buf, D->shot_buf_mem, 0);
    vkMapMemory(D->dev, D->shot_buf_mem, 0, bc.size, 0, &D->shot_map);
    D->shot_w = w;
    D->shot_h = h;
    D->shot_bgra = fmt == VK_FORMAT_B8G8R8A8_UNORM || fmt == VK_FORMAT_B8G8R8A8_SRGB;
    return 1;
}

static void shot_write(void)
{
    static int n;
    char path[1100];
    if (!D->shot_pending)
        return;
    D->shot_pending = 0;
    snprintf(path, sizeof path, "%s/pause_%03d.png", getenv("RM_PAUSE_SHOTS"), n++);
    if (brr_png_write(path, D->shot_map, D->shot_w, D->shot_h, D->shot_w * 4, D->shot_bgra))
        fprintf(stderr, "remastered: pause shot %s\n", path);
}

static void draw_quad(VkCommandBuffer cmd, VkPipeline p, VkDescriptorSet set, const OvPush *pc, int w, int h)
{
    VkViewport v = { 0, 0, (float)w, (float)h, 0, 1 };
    VkRect2D sc = { { 0, 0 }, { (uint32_t)w, (uint32_t)h } };
    vkCmdSetViewport(cmd, 0, 1, &v);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, D->lay, 0, 1, &set, 0, NULL);
    vkCmdPushConstants(cmd, D->lay, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof *pc, pc);
    vkCmdDraw(cmd, 4, 1, 0, 0);
}

static void small_pass(VkCommandBuffer cmd, VkFramebuffer fb, VkPipeline p, VkDescriptorSet set, const OvPush *pc)
{
    VkRenderPassBeginInfo rb = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    rb.renderPass = D->small_pass;
    rb.framebuffer = fb;
    rb.renderArea.extent.width = (uint32_t)D->sw;
    rb.renderArea.extent.height = (uint32_t)D->sh;
    vkCmdBeginRenderPass(cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
    draw_quad(cmd, p, set, pc, D->sw, D->sh);
    vkCmdEndRenderPass(cmd);
}

static void final_pass(const RmOvVk *c, VkRenderPass pass, VkFramebuffer fb, int k, int sw, int sh)
{
    OvPush pc;
    {
        VkRenderPassBeginInfo rb = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
        VkClearValue black;
        int tw = c->tw, th = c->th;
        memset(&black, 0, sizeof black);
        black.color.float32[3] = 1.0f;
        rb.renderPass = pass;
        rb.framebuffer = fb;
        rb.renderArea.extent.width = (uint32_t)tw;
        rb.renderArea.extent.height = (uint32_t)th;
        rb.clearValueCount = 1;
        rb.pClearValues = &black;
        vkCmdBeginRenderPass(c->cmd, &rb, VK_SUBPASS_CONTENTS_INLINE);
        if (D->have) {
            memset(&pc, 0, sizeof pc);
            pc.r[0] = c->rx / tw * 2 - 1;
            pc.r[1] = c->ry / th * 2 - 1;
            pc.r[2] = (c->rx + c->rw) / tw * 2 - 1;
            pc.r[3] = (c->ry + c->rh) / th * 2 - 1;
            pc.uv[2] = (float)c->scene_w / (float)(k * sw);
            pc.uv[3] = (float)c->scene_h / (float)(k * sh);
            pc.w0[0] = OV_DIM;
            draw_quad(c->cmd, D->grow, D->set_a_lin, &pc, tw, th);
        }
        if (D->pimg && D->panel_gen != ~0u) {
            float x, y, w, h;
            int sharp;
            rm_overlay_place(tw, th, D->pw, D->ph, &x, &y, &w, &h);
            sharp = (int)w % D->pw == 0 && (int)h % D->ph == 0;
            if (sharp != D->psharp) {
                set_image(D->set_panel, D->pview, sharp ? D->nearest : D->linear);
                D->psharp = sharp;
            }
            memset(&pc, 0, sizeof pc);
            pc.r[0] = x / tw * 2 - 1;
            pc.r[1] = y / th * 2 - 1;
            pc.r[2] = (x + w) / tw * 2 - 1;
            pc.r[3] = (y + h) / th * 2 - 1;
            pc.uv[2] = 1;
            pc.uv[3] = 1;
            draw_quad(c->cmd, D->panel, D->set_panel, &pc, tw, th);
        }
        vkCmdEndRenderPass(c->cmd);
    }
}

int rm_ov_vk_record(const RmOvVk *c)
{
    const RmOverlay *ov = rm_overlay_begin();
    OvPush pc;
    int k, sw, sh, i;
    float sigma, wt[OV_TAPS / 2 + 1];
    if (!ov)
        return 0;
    if (!init(c)) {
        rm_overlay_done();
        return 0;
    }
    shot_write();                       /* (the last record's, its frame done) */
    if (getenv("RM_OV_LOG"))            /* (a check: each record) */
        fprintf(stderr, "ov_vk: dev %p scene %p %dx%d target %dx%d fmt %d final %d cap %u/%u panel %u/%u have %d "
                "pipes %p %p %p %p pass %p\n", (void *)c->dev, (void *)c->scene, c->scene_w, c->scene_h, c->tw, c->th,
                (int)c->target_format, (int)c->target_final, ov->capture_gen, D->cap_gen, ov->panel_gen, D->panel_gen,
                D->have, (void *)D->shrink, (void *)D->blur, (void *)D->grow, (void *)D->panel, (void *)D->final_pass);
    if (c->target_format != D->final_fmt || c->target_final != D->final_layout || !D->final_pass) {
        /* the target's format and final layout: its pass and pipelines */
        if (D->grow)
            vkDestroyPipeline(D->dev, D->grow, NULL);
        if (D->panel)
            vkDestroyPipeline(D->dev, D->panel, NULL);
        if (D->final_pass)
            vkDestroyRenderPass(D->dev, D->final_pass, NULL);
        D->final_pass = make_pass(c->target_format, 1, c->target_final);
        D->grow = make_pipe(D->final_pass, k_ov_grow_frag, sizeof k_ov_grow_frag, 0);
        D->panel = make_pipe(D->final_pass, k_ov_panel_frag, sizeof k_ov_panel_frag, 1);
        D->final_fmt = c->target_format;
        D->final_layout = c->target_final;
    }
    rm_overlay_blur_plan(c->scene_w, c->scene_h, &k, &sw, &sh, &sigma);
    memset(&pc, 0, sizeof pc);
    pc.r[0] = -1;
    pc.r[1] = -1;
    pc.r[2] = 1;
    pc.r[3] = 1;
    pc.uv[2] = 1;
    pc.uv[3] = 1;
    if (ov->capture_gen != D->cap_gen && small_targets(sw, sh)) {   /* the backdrop */
        D->cap_gen = ov->capture_gen;
        if (c->scene != D->scene_view) {
            set_image(D->set_scene, c->scene, D->nearest);
            D->scene_view = c->scene;
        }
        pc.a[0] = k;
        pc.a[1] = c->gamma;
        pc.a[2] = c->scene_w;
        pc.a[3] = c->scene_h;
        small_pass(c->cmd, D->a.fb, D->shrink, D->set_scene, &pc);
        rm_overlay_weights(sigma, wt);
        for (i = 0; i < 4; i++)
            pc.w0[i] = wt[i];
        for (i = 0; i < 3; i++)
            pc.w1[i] = wt[4 + i];
        pc.a[0] = 1;
        pc.a[1] = 0;
        small_pass(c->cmd, D->b.fb, D->blur, D->set_a, &pc);
        pc.a[0] = 0;
        pc.a[1] = 1;
        small_pass(c->cmd, D->a.fb, D->blur, D->set_b, &pc);
        D->have = 1;
    }
    if (ov->panel && ov->panel_gen != D->panel_gen && panel_image(ov->pw, ov->ph)) {   /* the panel, uploaded */
        VkBufferImageCopy r;
        memcpy(D->stage_map, ov->panel, (size_t)ov->pw * ov->ph * 4);
        image_barrier(c->cmd, D->pimg, D->panel_gen == ~0u ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_WRITE_BIT,
                      VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        memset(&r, 0, sizeof r);
        r.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        r.imageSubresource.layerCount = 1;
        r.imageExtent.width = (uint32_t)ov->pw;
        r.imageExtent.height = (uint32_t)ov->ph;
        r.imageExtent.depth = 1;
        vkCmdCopyBufferToImage(c->cmd, D->stage, D->pimg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r);
        image_barrier(c->cmd, D->pimg, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                      VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
        D->panel_gen = ov->panel_gen;
    }
    final_pass(c, D->final_pass, c->target_fb, k, sw, sh);
    if (getenv("RM_PAUSE_SHOTS") && D->panel_gen != D->shot_gen && shot_targets(c->target_format, c->tw, c->th)) {
        VkBufferImageCopy cp;
        D->shot_gen = D->panel_gen;
        final_pass(c, D->shot_pass, D->shot_fb, k, sw, sh);
        memset(&cp, 0, sizeof cp);
        cp.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        cp.imageSubresource.layerCount = 1;
        cp.imageExtent.width = (uint32_t)c->tw;
        cp.imageExtent.height = (uint32_t)c->th;
        cp.imageExtent.depth = 1;
        vkCmdCopyImageToBuffer(c->cmd, D->shot_img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, D->shot_buf, 1, &cp);
        D->shot_pending = 1;
    }
    rm_overlay_done();
    return 1;
}
