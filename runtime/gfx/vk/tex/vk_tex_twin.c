// Depth twins: a D32_SFLOAT copy of a colour texture that a shader samples with a depth compare. Maxwell compares
// against the first channel of any float or normalized texture; Vulkan only against formats with
// SAMPLED_IMAGE_DEPTH_COMPARISON, which no colour format has (VUID-vkCmdDraw-None-06479): RADV compares them anyway,
// another driver may return anything. Two kinds, by who writes the colour image:
// - Filled by the uploads: an R32_SFLOAT 2D texture only the CPU writes (MKW's minimap, fs e58f1f90bbda8c9f, a 4x4
//   texture in its shadow slot every frame; val-free2, 21/11/2026). Made on its first binding (tex_info_full) and
//   refreshed by every upload of its entry (vk_tex_upload.c calls tex_twin_copy), so a descriptor memo that skips the
//   lookup still reads current data.
// - Drawn from the colour image: any other float or normalized 2D, 2D array or cube texture, the ones the GPU writes
//   included (Tennis: the lighting FS of the match's court binds a 1024x1024 R16G16_UNORM render target to its second
//   shadow array on the frames of the court's introduction; tess-val, dc-twin, 15/12/2026). Made and drawn by
//   vk_exec_depth_twins before the draw or dispatch that samples it, outside a render pass: a full-screen pass per level
//   and layer writes the first channel as depth (runtime/shaders/texture/depth_twin.frag). It is drawn again on its
//   first use in each command buffer and after each write to the colour image recorded since (tex_twin_touched bumps
//   dtwin_gen): the chunks of MTF_REPLAY_PAR record one submission on several threads in any order, so whether a twin
//   is current can only be known for the command buffer this thread records, where the writes before the draw are in
//   order with it. A command buffer's earlier writes by other chunks run before it on the GPU, so its first drawing
//   sees them.
// Integer, compressed, 3D and multisampled textures get none (logged; the colour image is then bound as before).
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "depth_twin_spv.h"
#include "hdr_fullscreen_spv.h"
#include "vk_exec.h"
#include "vk_tex_internal.h"

#define TWIN_MAX_VIEWS 96   // levels x layers a drawn twin may have (a cube array of 16 faces with 6 levels)

static int twin_supported(void) {
    static int ok = -1;
    if (ok >= 0) return ok;
    VkFormatProperties3 p3 = {.sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3};
    VkFormatProperties2 p = {.sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2, .pNext = &p3};
    vkGetPhysicalDeviceFormatProperties2(vk_ctx()->phys, VK_FORMAT_D32_SFLOAT, &p);
    VkFormatFeatureFlags2 need = VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_2_TRANSFER_DST_BIT |
                                 VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_DEPTH_COMPARISON_BIT |
                                 VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT;
    ok = (p3.optimalTilingFeatures & need) == need;
    if (!ok) rt_log("vk: D32_SFLOAT lacks sampling with a compare: colour textures in shadow slots stay colour");
    return ok;
}

// Formats whose first channel a sampler reads as a float: the ones a drawn twin is made from
static int drawable_format(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R8_UNORM: case VK_FORMAT_R8_SNORM: case VK_FORMAT_R8G8_UNORM: case VK_FORMAT_R8G8_SNORM:
    case VK_FORMAT_R16_UNORM: case VK_FORMAT_R16_SNORM: case VK_FORMAT_R16_SFLOAT:
    case VK_FORMAT_R16G16_UNORM: case VK_FORMAT_R16G16_SNORM: case VK_FORMAT_R16G16_SFLOAT:
    case VK_FORMAT_R32_SFLOAT: case VK_FORMAT_R32G32_SFLOAT:
    case VK_FORMAT_R8G8B8A8_UNORM: case VK_FORMAT_R8G8B8A8_SNORM: case VK_FORMAT_R8G8B8A8_SRGB:
    case VK_FORMAT_B8G8R8A8_UNORM: case VK_FORMAT_B8G8R8A8_SRGB:
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32: case VK_FORMAT_B10G11R11_UFLOAT_PACK32:
    case VK_FORMAT_R16G16B16A16_UNORM: case VK_FORMAT_R16G16B16A16_SNORM: case VK_FORMAT_R16G16B16A16_SFLOAT:
    case VK_FORMAT_R32G32B32A32_SFLOAT:
        return 1;
    default:
        return 0;
    }
}

static int gpu_written(const Tex *e) { return e->pub.gpu_owned || e->wr_fence; }

// The upload-filled kind: an R32_SFLOAT 2D texture the CPU fills and the GPU never wrote
static int filled_kind(const Tex *e) {
    const VkTexImage *img = &e->pub;
    return img->format == VK_FORMAT_R32_SFLOAT && img->type == VK_IMAGE_TYPE_2D && img->samples == 1 &&
           img->mirrored && e->t.mem && !gpu_written(e);
}

// The twin image, in GENERAL behind the upload batch's barrier. 0 when it cannot be made.
static int make_twin(Tex *e) {
    static volatile int32_t n_fail;
    const VkTexImage *img = &e->pub;
    VkCtx *c = vk_ctx();
    VkImageCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
                            .format = VK_FORMAT_D32_SFLOAT, .extent = {img->width, img->height, 1},
                            .mipLevels = img->levels, .arrayLayers = img->layers, .samples = VK_SAMPLE_COUNT_1_BIT,
                            .tiling = VK_IMAGE_TILING_OPTIMAL,
                            // the attachment usage for both kinds: a filled twin is drawn once the GPU writes its texture
                            .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                     VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED};
    if (img->view_type == VK_IMAGE_VIEW_TYPE_CUBE || img->view_type == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY)
        ci.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    VmaAllocationCreateInfo ai = {.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
    VkImage im;
    VmaAllocation al;
    if (vmaCreateImage(c->vma, &ci, &ai, &im, &al, NULL) != VK_SUCCESS) {
        log_limited(&n_fail, "texture %#llx: depth twin (%ux%u, %u levels, %u layers) could not be created",
                    (unsigned long long)img->addr, img->width, img->height, img->levels, img->layers);
        return 0;
    }
    VkTexImage tw = *img;   // shape, swizzle and address as the entry's, for views and logs
    tw.image = im, tw.format = VK_FORMAT_D32_SFLOAT, tw.aspect = VK_IMAGE_ASPECT_DEPTH_BIT, tw.usage = ci.usage;
    tw.alpha_one = 0, memset(tw.chan, 0, sizeof tw.chan);
    tw.block_views = tw.block_ca_skipped = tw.fb_usage = tw.listed = tw.fb_learned = 0, tw.twin = VK_FORMAT_UNDEFINED;
    VkCommandBuffer cb = vk_upload_begin();
    VkImageMemoryBarrier2 b = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
                               .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                               .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
                               .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                               .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                               .image = im, .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, img->levels, 0, img->layers}};
    VkDependencyInfo di = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &b};
    vkCmdPipelineBarrier2(cb, &di);
    vk_upload_end();
    e->dtwin = tw, e->dtwin_alloc = al, e->dtwin_drawn = 0, e->dtwin_gen = 0;
    return 1;
}

static void destroy_views(Tex *e) {
    if (e->dtwin_src) vk_defer_view(e->dtwin_src);
    if (e->dtwin_att) {
        for (uint32_t i = 0; i < e->dtwin.levels * e->dtwin.layers; i++)
            if (e->dtwin_att[i]) vk_defer_view(e->dtwin_att[i]);
        free(e->dtwin_att);
    }
    e->dtwin_src = VK_NULL_HANDLE, e->dtwin_att = NULL;
}

// The views a drawing needs: the colour image as a 2D array and a depth view per level and layer of the twin
static int make_views(Tex *e) {
    const VkTexImage *img = &e->pub;
    VkDevice dev = vk_ctx()->device;
    uint32_t n = img->levels * img->layers;
    e->dtwin_att = calloc(n, sizeof *e->dtwin_att);
    VkImageViewCreateInfo vi = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img->image,
                                .viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY, .format = img->format,
                                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, img->levels, 0, img->layers}};
    int ok = e->dtwin_att && vkCreateImageView(dev, &vi, NULL, &e->dtwin_src) == VK_SUCCESS;
    for (uint32_t l = 0; ok && l < img->levels; l++)
        for (uint32_t a = 0; ok && a < img->layers; a++) {
            VkImageViewCreateInfo av = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = e->dtwin.image,
                                        .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_D32_SFLOAT,
                                        .subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, l, 1, a, 1}};
            ok = vkCreateImageView(dev, &av, NULL, &e->dtwin_att[l * img->layers + a]) == VK_SUCCESS;
        }
    if (!ok) destroy_views(e);
    return ok;
}

// For a shadow slot in tex_info_full: the twin the slot reads in place of img, NULL to bind img as it is. Makes the
// upload-filled kind; the drawn kind is made by vk_texture_depth_twin_due_locked before the draw.
const VkTexImage *vk_texture_depth_twin_locked(const VkTexImage *img) {
    Tex *e = (Tex *)img;   // vk_texture_by_id_locked hands out &e->pub
    if (e->dtwin.image) return &e->dtwin;
    if (!filled_kind(e) || !twin_supported() || !make_twin(e)) return NULL;
    rt_log("vk: texture %#llx (R32_SFLOAT %ux%u, %u layers) is sampled with a depth compare: a D32_SFLOAT twin is bound "
           "in its place", (unsigned long long)img->addr, img->width, img->height, img->layers);
    upload_again(e);   // fills both from the storage, in the batch that made the twin GENERAL
    return &e->dtwin;
}

// Drawn twins already current in the command buffer this thread records: the twin and the dtwin_gen it was drawn at
static _Thread_local struct {
    const Tex *e;
    VkImage twin;
    VkCommandBuffer cb;
    uint64_t fence;
    uint32_t gen;
} drawn_in[8];
static _Thread_local unsigned drawn_next;

static int drawn_here(const Tex *e, VkCommandBuffer cb, uint64_t fence) {
    for (unsigned i = 0; i < 8; i++)
        if (drawn_in[i].e == e && drawn_in[i].twin == e->dtwin.image && drawn_in[i].cb == cb &&
            drawn_in[i].fence == fence && drawn_in[i].gen == e->dtwin_gen)
            return 1;
    return 0;
}

// img sits in a shadow slot of the draw or dispatch being recorded into cb: 1 when its twin must be drawn first
// (vk_texture_depth_twin_draw_locked, outside a render pass). Makes the drawn kind on first use, or turns a filled
// twin into one once the GPU writes its texture. Texture lock held.
int vk_texture_depth_twin_due_locked(const VkTexImage *img, VkCommandBuffer cb) {
    static volatile int32_t n_fmt, n_views;
    if (img->aspect & VK_IMAGE_ASPECT_DEPTH_BIT) return 0;
    Tex *e = (Tex *)img;
    if (!e->dtwin.image || !e->dtwin_drawn) {
        if (filled_kind(e)) return 0;   // tex_info_full makes it, the uploads fill it
        if (!drawable_format(img->format) || img->samples != 1 || img->type != VK_IMAGE_TYPE_2D ||
            img->levels * img->layers > TWIN_MAX_VIEWS || !(img->usage & VK_IMAGE_USAGE_SAMPLED_BIT)) {
            log_limited(&n_fmt, "texture %#llx (VkFormat %d, %ux%u, %u levels, %u layers, %s) sampled with a depth "
                                "compare: no depth twin for it (bound as colour)", (unsigned long long)img->addr,
                        (int)img->format, img->width, img->height, img->levels, img->layers,
                        gpu_written(e) ? "GPU-written" : "CPU-written");
            return 0;
        }
        if (!twin_supported() || (!e->dtwin.image && !make_twin(e))) return 0;
        if (!make_views(e)) {
            log_limited(&n_views, "texture %#llx: the views of its depth twin could not be created (bound as colour)",
                        (unsigned long long)img->addr);
            return 0;
        }
        e->dtwin_drawn = 1;
        rt_log("vk: texture %#llx (VkFormat %d, %ux%u, %u levels, %u layers, %s) is sampled with a depth compare: a "
               "D32_SFLOAT twin drawn from its first channel is bound in its place", (unsigned long long)img->addr,
               (int)img->format, img->width, img->height, img->levels, img->layers,
               gpu_written(e) ? "GPU-written" : "CPU-written");
    }
    return !drawn_here(e, cb, vk_exec_recording_fence());
}

// The drawing pass: hdr_fullscreen.vert's triangle and depth_twin.frag, depth always written, the source pushed
static struct {
    int tried;
    PFN_vkCmdPushDescriptorSetKHR push;
    VkDescriptorSetLayout dsl;
    VkPipelineLayout layout;
    VkPipeline pipe;
} DP;

static VkShaderModule module(VkDevice dev, const uint32_t *code, size_t size) {
    VkShaderModuleCreateInfo mi = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = size, .pCode = code};
    VkShaderModule m = VK_NULL_HANDLE;
    return vkCreateShaderModule(dev, &mi, NULL, &m) == VK_SUCCESS ? m : VK_NULL_HANDLE;
}

static int draw_pipeline(void) {   // texture lock held: made once
    if (DP.tried) return DP.pipe != VK_NULL_HANDLE;
    DP.tried = 1;
    VkCtx *c = vk_ctx();
    DP.push = (PFN_vkCmdPushDescriptorSetKHR)vkGetDeviceProcAddr(c->device, "vkCmdPushDescriptorSetKHR");
    VkDescriptorSetLayoutBinding b = {.binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
                                      .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT};
    VkDescriptorSetLayoutCreateInfo dl = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                          .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR,
                                          .bindingCount = 1, .pBindings = &b};
    VkPushConstantRange pr = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, 8};
    VkPipelineLayoutCreateInfo li = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1,
                                     .pSetLayouts = &DP.dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pr};
    if (!DP.push || vkCreateDescriptorSetLayout(c->device, &dl, NULL, &DP.dsl) != VK_SUCCESS ||
        vkCreatePipelineLayout(c->device, &li, NULL, &DP.layout) != VK_SUCCESS) {
        rt_log("vk: the depth twins' drawing pass could not be created: colour textures in shadow slots stay colour");
        return 0;
    }
    VkShaderModule vs = module(c->device, hdr_fullscreen_spv, sizeof hdr_fullscreen_spv),
                   fs = module(c->device, depth_twin_spv, sizeof depth_twin_spv);
    VkPipelineShaderStageCreateInfo st[2] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs,
         .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs,
         .pName = "main"}};
    VkPipelineVertexInputStateCreateInfo vi = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia = {.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
                                                 .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkPipelineViewportStateCreateInfo vp = {.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    VkPipelineRasterizationStateCreateInfo rs = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
                                                 .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE,
                                                 .lineWidth = 1.0f};
    VkPipelineMultisampleStateCreateInfo ms = {.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
                                               .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    VkPipelineDepthStencilStateCreateInfo dss = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
                                                 .depthTestEnable = VK_TRUE, .depthWriteEnable = VK_TRUE,
                                                 .depthCompareOp = VK_COMPARE_OP_ALWAYS};
    VkPipelineColorBlendStateCreateInfo cbs = {.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    // the counted forms: the replay's command buffers take only the calls the recorder thread has packets for (vk_rec.h)
    VkDynamicState dyn[2] = {VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT, VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT};
    VkPipelineDynamicStateCreateInfo ds = {.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
                                           .dynamicStateCount = 2, .pDynamicStates = dyn};
    VkPipelineRenderingCreateInfo ri = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
                                        .depthAttachmentFormat = VK_FORMAT_D32_SFLOAT};
    VkGraphicsPipelineCreateInfo gi = {.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri,
                                       .stageCount = 2, .pStages = st, .pVertexInputState = &vi,
                                       .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs,
                                       .pMultisampleState = &ms, .pDepthStencilState = &dss, .pColorBlendState = &cbs,
                                       .pDynamicState = &ds, .layout = DP.layout};
    VkResult r = vs && fs ? vkCreateGraphicsPipelines(c->device, VK_NULL_HANDLE, 1, &gi, NULL, &DP.pipe) : VK_ERROR_UNKNOWN;
    if (vs) vkDestroyShaderModule(c->device, vs, NULL);
    if (fs) vkDestroyShaderModule(c->device, fs, NULL);
    if (r != VK_SUCCESS) {
        DP.pipe = VK_NULL_HANDLE;
        rt_log("vk: the depth twins' drawing pass could not be created: colour textures in shadow slots stay colour");
        return 0;
    }
    return 1;
}

// Draws img's twin from its colour image into cb, outside a render pass, between full barriers: the colour image's
// writes before it, the draws that sample the twin after it. The caller forgets what it had bound. Texture lock held.
void vk_texture_depth_twin_draw_locked(const VkTexImage *img, VkCommandBuffer cb) {
    Tex *e = (Tex *)img;
    if (!e->dtwin_drawn || !draw_pipeline()) return;
    barrier(cb, ALL_RW, ALL_RW);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, DP.pipe);
    VkDescriptorImageInfo ii = {VK_NULL_HANDLE, e->dtwin_src, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet wr = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 0, .descriptorCount = 1,
                               .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = &ii};
    rec_push(DP.push, cb, VK_PIPELINE_BIND_POINT_GRAPHICS, DP.layout, 0, 1, &wr);
    for (uint32_t l = 0; l < img->levels; l++) {
        uint32_t w = mip(img->width, l), h = mip(img->height, l);
        VkViewport v = {0, 0, (float)w, (float)h, 0, 1};
        VkRect2D s = {{0, 0}, {w, h}};
        for (uint32_t a = 0; a < img->layers; a++) {
            VkRenderingAttachmentInfo da = {.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
                                            .imageView = e->dtwin_att[l * img->layers + a],
                                            .imageLayout = VK_IMAGE_LAYOUT_GENERAL,
                                            .loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                            .storeOp = VK_ATTACHMENT_STORE_OP_STORE};
            VkRenderingInfo ri = {.sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = s, .layerCount = 1,
                                  .pDepthAttachment = &da};
            vkCmdBeginRendering(cb, &ri);
            vkCmdSetViewportWithCount(cb, 1, &v);
            vkCmdSetScissorWithCount(cb, 1, &s);
            int32_t pc[2] = {(int32_t)a, (int32_t)l};
            vkCmdPushConstants(cb, DP.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, pc);
            vkCmdDraw(cb, 3, 1, 0, 0);
            vkCmdEndRendering(cb);
        }
    }
    barrier(cb, ALL_RW, ALL_RW);
    unsigned i = drawn_next++ % 8;
    drawn_in[i].e = e, drawn_in[i].twin = e->dtwin.image, drawn_in[i].cb = cb;
    drawn_in[i].fence = vk_exec_recording_fence(), drawn_in[i].gen = e->dtwin_gen;
}

// From upload(), in its open batch, after the colour copy: the same regions from a copy of the staging texels, each
// clamped to [0, 1] (a D32_SFLOAT copy from a buffer is undefined outside it without VK_EXT_depth_range_unrestricted;
// NaN to 0). The caller's closing barrier covers this copy too.
void tex_twin_copy(Tex *e, VkCommandBuffer cb, const uint8_t *stg, VkDeviceSize total, const VkBufferImageCopy *rg, uint32_t n) {
    static volatile int32_t n_clamped;
    VkBuffer tb;
    float *dst = vk_staging(total, &tb, NULL);
    const float *src = (const float *)stg;
    uint64_t clamped = 0;
    for (VkDeviceSize i = 0; i < total / 4; i++) {
        float v = src[i], k = isnan(v) ? 0.0f : v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
        clamped += k != v || isnan(v);
        dst[i] = k;
    }
    if (clamped)
        log_limited(&n_clamped, "texture %#llx: %llu texels outside [0, 1] clamped in its depth twin (a compare against "
                                "them may differ from the console's)", (unsigned long long)e->pub.addr,
                    (unsigned long long)clamped);
    VkBufferImageCopy r[64];
    for (uint32_t i = 0; i < n; i += 64) {
        uint32_t m = n - i < 64 ? n - i : 64;
        for (uint32_t j = 0; j < m; j++) r[j] = rg[i + j], r[j].imageSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        vkCmdCopyBufferToImage(cb, tb, e->dtwin.image, VK_IMAGE_LAYOUT_GENERAL, m, r);
    }
}

// destroy_tex, texture lock held, inside its vk_mem_defer_use bracket
void tex_twin_destroy(Tex *e) {
    if (!e->dtwin.image) return;
    destroy_views(e);
    vk_exec_image_gone(e->dtwin.image);
    vk_defer_image(e->dtwin.image, e->dtwin_alloc);
    e->dtwin.image = VK_NULL_HANDLE, e->dtwin_alloc = NULL, e->dtwin_drawn = 0;
}
