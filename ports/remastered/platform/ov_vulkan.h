/* ov_vulkan.h: what a Vulkan renderer hands the pause screen's overlay
 * (ov_vulkan.c) in place of its blit to the swapchain image */
#ifndef RM_OV_VULKAN_H
#define RM_OV_VULKAN_H
#include <vulkan/vulkan.h>

typedef struct RmOvVk {
    VkPhysicalDevice phys;
    VkDevice dev;
    VkCommandBuffer cmd;                /* recording, outside a render pass, its last frame done */
    VkImageView scene;                  /* the finished picture, SHADER_READ_ONLY_OPTIMAL, row 0 at the top */
    int scene_w, scene_h;
    VkFormat target_format;             /* the swapchain image's */
    VkFramebuffer target_fb;            /* the renderer's, of that one image */
    VkImageLayout target_final;         /* what the image is left as (PRESENT_SRC_KHR, or TRANSFER_SRC
                                           for a renderer that blits it on: Boss Rally's) */
    int tw, th;
    float rx, ry, rw, rh;               /* the picture's place, target pixels from the top left */
    int gamma;                          /* the picture wants the VI's square root */
} RmOvVk;

/* recorded into c->cmd: 1, or 0 when the screen is shut (nothing recorded) */
int rm_ov_vk_record(const RmOvVk *c);

#endif
