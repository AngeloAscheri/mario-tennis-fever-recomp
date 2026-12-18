// The command buffer being recorded by the draw replay (vk_draw_internal.h): per command buffer the replay keeps
// transient memory (support buffers, copied uniform ranges, generated indices), descriptor pools and the storage-buffer
// ranges the GPU may write; all of it is freed, and the ranges are reported with vk_gpu_written, from one completion
// callback once the submission's fence is done (the write watch does not see GPU writes). And the state recorded into it
// outside descriptors: pipeline, fixed-function state, vertex buffers, feedback barriers.
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "host.h"
#include "nvn_api.h"
#include "nvn_hmap.h"
#include "tex.h"
#include "vk_temporal.h"
#include "vk.h"
#include "vk_draw_internal.h"
#include "vk_seg.h"
#include "vk_exec.h"
#include "platform/platform.h"

#define CHUNK_BYTES (4u << 20)

static void *grow(void *p, int *cap, size_t elem) {
    *cap = *cap ? *cap * 2 : 8;
    p = realloc(p, elem * (size_t)*cap);
    if (!p) rt_fatal("vk: out of memory");
    return p;
}

// ---- resources of one command buffer, freed by its completion callback

typedef struct { VkBuffer buf; VmaAllocation alloc; uint8_t *map; uint64_t size, used; } Chunk;
typedef struct { uint64_t addr, size; int own; } Range;   // own: reported at the fence here (vk_exec_written.c)
struct CbRes {
    Chunk *chunks;
    int nchunks, cchunks;
    VkDescriptorPool *pools;
    int npools, cpools;
    Range *written;
    int nwritten, cwritten;
    int32_t *wslot;    // open-addressing index of written (-1 empty), 2 * cwritten slots: note_written's lookup
};

_Thread_local CbRes *cur;
_Thread_local uint64_t cur_fence;

// Descriptor pools and full-size transient chunks go back to these lists when their command buffer completes, instead
// of being destroyed and created again for the next one: each creation is a driver memory allocation (on Windows an
// allocation, a map and a paging-fence wait on the CPU), about ten of them per frame inside the replay.
#define SPARE_POOLS 64
#define SPARE_CHUNKS 16
static PlatMutex spare_lock = PLAT_MUTEX_INIT;
static VkDescriptorPool spare_pool[SPARE_POOLS];
static Chunk spare_chunk[SPARE_CHUNKS];
static int nspare_pool, nspare_chunk;
static int64_t pools_made;   // descriptor pools created: they are kept (spare or in use) until shutdown

void vk_exec_cb_pools(int64_t *made, int *spare) {
    *made = __atomic_load_n(&pools_made, __ATOMIC_RELAXED), *spare = __atomic_load_n(&nspare_pool, __ATOMIC_RELAXED);
}

static void written_one(void *ctx, int i) {
    const CbRes *r = ctx;
    if (r->written[i].own) vk_gpu_written(r->written[i].addr, r->written[i].size);
}

static void cb_done(void *arg) {   // completion thread
    CbRes *r = arg;
    VkCtx *c = vk_ctx();
    // MTF_WB_PAR: a callback with enough bytes to compare shares its ranges out (vk_wb_par.c)
    uint64_t wbytes = 0;
    int nown = 0;
    for (int i = 0; i < r->nwritten; i++)
        if (r->written[i].own) wbytes += r->written[i].size, nown++;
    if (nown >= 4 && wbytes >= (256u << 10)) vk_wb_par(r->nwritten, written_one, r);
    else
        for (int i = 0; i < r->nwritten; i++)
            if (r->written[i].own) vk_gpu_written(r->written[i].addr, r->written[i].size);
    for (int i = 0; i < r->npools; i++) {
        vkResetDescriptorPool(c->device, r->pools[i], 0);
        plat_mutex_lock(&spare_lock);
        int kept = nspare_pool < SPARE_POOLS;
        if (kept) spare_pool[nspare_pool++] = r->pools[i];
        plat_mutex_unlock(&spare_lock);
        if (!kept) vkDestroyDescriptorPool(c->device, r->pools[i], NULL);
    }
    for (int i = 0; i < r->nchunks; i++) {
        plat_mutex_lock(&spare_lock);
        int kept = r->chunks[i].size == CHUNK_BYTES && nspare_chunk < SPARE_CHUNKS;
        if (kept) spare_chunk[nspare_chunk++] = r->chunks[i];
        plat_mutex_unlock(&spare_lock);
        if (!kept) vmaDestroyBuffer(c->vma, r->chunks[i].buf, r->chunks[i].alloc);
    }
    free(r->written), free(r->wslot), free(r->pools), free(r->chunks), free(r);
}

CbRes *cb_res_new(VkExec *ex) {
    cur = calloc(1, sizeof *cur);
    if (!cur) rt_fatal("vk: out of memory");
    cur_fence = ex->fence;
    memset(&B, 0, sizeof B);
    vk_completion_add(ex->fence, cb_done, cur);
    return cur;
}

// MTF_SCRATCH_MEM=host|wc|dev (a measurement, default host): where the transient buffers go. host: cached system memory
// (VMA's choice for HOST_ACCESS_RANDOM); wc: write-combined system memory; dev: device-local host-visible memory (the
// carve-out of an APU, the BAR of a discrete GPU). The replay only writes them (memcpy), so wc and dev cost the CPU
// nothing more; the GPU reads uniform blocks, c0 and the bindless rows from them on every draw (bl-scr).
static int scratch_mem(void) {
    static int m = -1;
    if (m < 0) {
        const char *e = cfg_get("MTF_SCRATCH_MEM");
        m = e && !strcmp(e, "wc") ? 1 : e && !strcmp(e, "dev") ? 2 : 0;
    }
    return m;
}

uint8_t *scratch(VkExec *ex, uint64_t size, VkBuffer *buf, VkDeviceSize *off) {
    CbRes *r = cb_res(ex);
    size = (size + 255) & ~255ull;
    Chunk *c = r->nchunks ? &r->chunks[r->nchunks - 1] : NULL;
    if (!c || c->used + size > c->size) {
        if (r->nchunks == r->cchunks) r->chunks = grow(r->chunks, &r->cchunks, sizeof *r->chunks);
        c = &r->chunks[r->nchunks];
        uint64_t n = size > CHUNK_BYTES ? size : CHUNK_BYTES;
        int reused = 0;
        if (n == CHUNK_BYTES) {
            plat_mutex_lock(&spare_lock);
            if (nspare_chunk) *c = spare_chunk[--nspare_chunk], reused = 1;
            plat_mutex_unlock(&spare_lock);
        }
        if (reused) {
            c->used = 0;
            r->nchunks++;
            *buf = c->buf;
            *off = 0;
            c->used = size;
            return c->map;
        }
        VkBufferCreateInfo bi = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = n,
                                 .usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                                          VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                                          VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | vk_bda_usage()};
        int sm = scratch_mem();
        VmaAllocationCreateInfo ai = {.usage = sm == 2 ? VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE : VMA_MEMORY_USAGE_AUTO_PREFER_HOST,
                                      .flags = (sm ? VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT
                                                   : VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT) |
                                               VMA_ALLOCATION_CREATE_MAPPED_BIT};
        VmaAllocationInfo info;
        VkResult res = vmaCreateBuffer(vk_ctx()->vma, &bi, &ai, &c->buf, &c->alloc, &info);
        if (res != VK_SUCCESS) {   // new.log, 09/11/2026: a 4 MiB chunk ended a capture replay at MTF_GPU_MEM_LIMIT=2048
            vk_mem_relieve(2 * n + (8ull << 20), "a transient buffer");
            res = vmaCreateBuffer(vk_ctx()->vma, &bi, &ai, &c->buf, &c->alloc, &info);
        }
        if (res != VK_SUCCESS) rt_fatal("vk: transient buffer of %llu bytes failed (%d)", (unsigned long long)n, (int)res);
        static int logged;
        if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED)) {
            VkMemoryPropertyFlags f = 0;
            vmaGetMemoryTypeProperties(vk_ctx()->vma, info.memoryType, &f);
            rt_log("vk: transient buffers in memory type %u (flags %#x, MTF_SCRATCH_MEM=%s)", info.memoryType, (unsigned)f,
                   sm == 2 ? "dev" : sm ? "wc" : "host");
        }
        c->map = info.pMappedData, c->size = n, c->used = 0;
        r->nchunks++;
    }
    *buf = c->buf;
    *off = c->used;
    uint8_t *p = c->map + c->used;
    c->used += size;
    return p;
}

// A submission writes ~330 distinct ranges (rt-z5) and a race frame binds a written storage buffer on most of its
// 2,300 draws: a linear search here was 1.4 % of the replay (rt-y1). A hash of the ranges, rebuilt when the list grows.
static uint32_t wslot_of(uint64_t addr, uint64_t size, int cap) {
    return (uint32_t)(((addr ^ size * 0x9E3779B97F4A7C15ull) * 0xBF58476D1CE4E5B9ull) >> 32) & (uint32_t)(2 * cap - 1);
}

static void wslot_put(CbRes *r, int i) {
    uint32_t k = wslot_of(r->written[i].addr, r->written[i].size, r->cwritten);
    while (r->wslot[k] >= 0) k = (k + 1) & (uint32_t)(2 * r->cwritten - 1);
    r->wslot[k] = i;
}

// MTF_TRACE_WPAGE=<hex> (diagnosis): each GPU write (a written storage buffer's binding, a copy, a clear, a counter)
// covering that guest page, with the program, the submission and the op's position in it, the first 64 (in the
// MTF_PROBE window if set): which shader writes what the game
// reads early (ht2: page 0x2a9bdc000, read by main+0x56b520 every ~68 frames, a 6-13 ms wait each). An address off
// the page start: only the writes covering that byte (the page's every-frame writers would use the 64 up).
void wpage_note(const VkExec *ex, uint64_t addr, uint64_t size, const char *what) {
    static uint64_t page = 1, at;
    static int n;
    if (page == 1) {
        const char *e = cfg_get("MTF_TRACE_WPAGE");
        at = e ? strtoull(e, NULL, 16) : 0;
        page = at & ~0xfffull;
    }
    if (!page || addr >= page + 0x1000 || addr + size <= page) return;
    if ((at & 0xfff) && (at < addr || at >= addr + size)) return;
    if (cfg_get("MTF_PROBE") && !seqwatch_probe()) return;   // with a probe window, only its writes
    if (__atomic_fetch_add(&n, 1, __ATOMIC_RELAXED) >= 64) return;
    const prog_t *p = ex->prog;
    // op: the op's position in its submission (where in the frame's work the GPU writes it)
    rt_log("vk: written page %#llx: %s %#llx+%#llx by program %llu (stage 0 code %#llx, %u stages), submission %llu, "
           "frame %llu, op %llu", (unsigned long long)page, what, (unsigned long long)addr, (unsigned long long)size,
           p ? (unsigned long long)p->serial : 0ull, p ? (unsigned long long)p->sd[0].data : 0ull, p ? p->nstage : 0u,
           (unsigned long long)ex->fence, (unsigned long long)vk_exec_presented, (unsigned long long)vk_exec_op_pos());
}

void note_written(VkExec *ex, uint64_t addr, uint64_t size) {
    wpage_note(ex, addr, size, "storage");
    CbRes *r = cb_res(ex);
    if (r->cwritten)
        for (uint32_t k = wslot_of(addr, size, r->cwritten); r->wslot[k] >= 0; k = (k + 1) & (uint32_t)(2 * r->cwritten - 1))
            if (r->written[r->wslot[k]].addr == addr && r->written[r->wslot[k]].size == size) return;
    if (r->nwritten == r->cwritten) {
        r->written = grow(r->written, &r->cwritten, sizeof *r->written);   // powers of two from 8: a mask indexes wslot
        free(r->wslot);
        if (!(r->wslot = malloc(sizeof *r->wslot * 2 * (size_t)r->cwritten))) rt_fatal("vk: out of memory");
        memset(r->wslot, 0xff, sizeof *r->wslot * 2 * (size_t)r->cwritten);
        for (int i = 0; i < r->nwritten; i++) wslot_put(r, i);
    }
    int own = vk_exec_wshare_owner(ex->fence, addr, size);   // kept either way: the lookup above skips it next time
    r->written[r->nwritten++] = (Range){addr, size, own};
    wslot_put(r, r->nwritten - 1);
    if (own) vk_mem_gpu_pending(addr, size);
}

void vk_exec_written_share(VkExec *ex) {
    vk_exec_wshare_set(ex->fence);
    if (cur && cur_fence == ex->fence)   // what this thread noted of the submission before its chunks
        for (int i = 0; i < cur->nwritten; i++)
            if (cur->written[i].own) vk_exec_wshare_owner(ex->fence, cur->written[i].addr, cur->written[i].size);
}

VkDescriptorSet alloc_set(VkExec *ex, VkDescriptorSetLayout layout) {
    CbRes *r = cb_res(ex);
    VkCtx *c = vk_ctx();
    for (int attempt = 0; attempt < 2; attempt++) {
        if (r->npools) {
            VkDescriptorSetAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                                              .descriptorPool = r->pools[r->npools - 1], .descriptorSetCount = 1,
                                              .pSetLayouts = &layout};
            VkDescriptorSet set;
            VkResult res = vkAllocateDescriptorSets(c->device, &ai, &set);
            if (res == VK_SUCCESS) return set;
            if (res != VK_ERROR_OUT_OF_POOL_MEMORY && res != VK_ERROR_FRAGMENTED_POOL) rt_fatal("vk: descriptor set allocation failed (%d)", (int)res);
        }
        // 512 sets per pool (2x the earlier 256): halves pool creation/reset churn on heavy chunks with many unique
        // descriptor sets; pools are recycled through spare_pool once the submission's fence completes.
        static const VkDescriptorPoolSize sizes[] = {
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 8192}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4096},
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 8192}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2048},
            {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 2048}, {VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, 512},
            {VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, 512}};
        VkDescriptorPoolCreateInfo pi = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 512,
                                         .poolSizeCount = sizeof sizes / sizeof sizes[0], .pPoolSizes = sizes};
        if (r->npools == r->cpools) r->pools = grow(r->pools, &r->cpools, sizeof *r->pools);
        VkDescriptorPool pool = VK_NULL_HANDLE;
        plat_mutex_lock(&spare_lock);
        if (nspare_pool) pool = spare_pool[--nspare_pool];
        plat_mutex_unlock(&spare_lock);
        if (!pool) {
            if (vkCreateDescriptorPool(c->device, &pi, NULL, &pool) != VK_SUCCESS) rt_fatal("vk: descriptor pool failed");
            plat_inc64(&pools_made);
        }
        r->pools[r->npools++] = pool;
    }
    rt_fatal("vk: descriptor set allocation failed twice");
    return VK_NULL_HANDLE;
}

// Releases the spare pools and chunks (vk_exec_draw_shutdown).
void vk_exec_cb_shutdown(void) {
    VkCtx *c = vk_ctx();
    for (int i = 0; i < nspare_pool; i++) vkDestroyDescriptorPool(c->device, spare_pool[i], NULL);
    for (int i = 0; i < nspare_chunk; i++) vmaDestroyBuffer(c->vma, spare_chunk[i].buf, spare_chunk[i].alloc);
    nspare_pool = nspare_chunk = 0;
}

// ---- state recorded outside descriptors

// mtf-recomp: a viewport past the device's limits (maxViewportDimensions, viewportBoundsRange) becomes the part of it
// on the render target, and fix the transform from the legal one's normalized coordinates to the game's, applied to
// the clip position by the last stage before the rasterizer (sm86/translate/glsl/head.py vp_fix, vs_fix, gs_emit):
// x' = sx x + bx w, with sx = W / W' and bx = 2 (ox - ox') / W' (ox the viewport's centre), the same for y. Both viewports map a
// position to the same pixel, and what the legal one clips lies outside the target or outside the game's viewport.
// Mario Tennis Fever's first shadow cascade is 15582x20353 on a 1024x1024 map, now and then 54391x61604 at x -25511
// (18/12/2026; RADV's limits: 16384, bounds +-32768; NVIDIA's 32768): Vulkan leaves such a viewport undefined, and
// RADV happened to draw it right. 0 when v is within the limits (fix then the identity).
static int vp_legal(const VkExec *ex, VkViewport *v, float fix[4]) {
    const VkPhysicalDeviceLimits *L = &vk_ctx()->props.limits;
    float lo = L->viewportBoundsRange[0], hi = L->viewportBoundsRange[1];
    float y0 = v->height < 0 ? v->y + v->height : v->y, y1 = v->height < 0 ? v->y : v->y + v->height;   // the y flip
    fix[0] = fix[1] = 1, fix[2] = fix[3] = 0;
    if (fabsf(v->width) <= (float)L->maxViewportDimensions[0] && fabsf(v->height) <= (float)L->maxViewportDimensions[1] &&
        v->x >= lo && v->x + v->width <= hi && y0 >= lo && y1 <= hi)
        return 0;
    float cx0 = fmaxf(v->x, 0), cx1 = fminf(v->x + v->width, (float)ex->pass_w);
    float cy0 = fmaxf(y0, 0), cy1 = fminf(y1, (float)ex->pass_h);
    VkViewport n = *v;
    if (cx1 - cx0 < 1 || cy1 - cy0 < 1) {   // nothing of it on the target: a 1x1 viewport whose transform clips all
        n.x = 0, n.y = v->height < 0 ? 1.0f : 0.0f, n.width = 1, n.height = v->height < 0 ? -1.0f : 1.0f;
        fix[0] = fix[1] = 0, fix[2] = fix[3] = 2;
        *v = n;
        return 1;
    }
    n.x = cx0, n.width = cx1 - cx0;
    n.y = v->height < 0 ? cy1 : cy0, n.height = v->height < 0 ? cy0 - cy1 : cy1 - cy0;
    fix[0] = v->width / n.width, fix[1] = v->height / n.height;
    fix[2] = 2 * ((v->x + v->width / 2) - (n.x + n.width / 2)) / n.width;
    fix[3] = 2 * ((v->y + v->height / 2) - (n.y + n.height / 2)) / n.height;
    *v = n;
    return 1;
}

void record_fixed(VkExec *ex, const VkPipeState *s) {
    VkCommandBuffer cb = ex->cb;
    // mtf-recomp: as many viewports and scissors as the game set (vk_exec_viewport_count), the two counts equal
    uint32_t nvp = vk_exec_viewport_count(ex);
    // legal viewports need the last stage before the rasterizer to apply the transforms (vp_legal): a geometry stage
    // (passthrough or emitting its own vertices), or a vertex stage with neither geometry nor tessellation after it
    uint8_t fix_on = s->gs ? (gfx_shader_vp_fix(s->gs) ? VK_VP_FIX_GS : 0)
                   : !s->tes && !s->mesh && gfx_shader_mesh_kind(s->vs) == GFX_MESH_NONE && gfx_shader_vp_fix(s->vs)
                       ? VK_VP_FIX_VS
                       : 0;
    if (fix_on != ex->vp_fix_on) ex->vp_fix_on = fix_on, ex->dirty |= VK_EXEC_DIRTY_VIEWPORT;
    if (ex->dirty & VK_EXEC_DIRTY_VIEWPORT) {
        VkViewport v[16];
        for (uint32_t i = 0; i < nvp; i++) {
            int set = ex->has_vp && (!i || i < ex->n_vp);
            float x = 0, y = 0, w = (float)ex->pass_w, h = (float)ex->pass_h;
            if (set) x = ex->vp[i][0], y = ex->vp[i][1], w = ex->vp[i][2], h = ex->vp[i][3];
            if (set) vk_tmp_scale_rect(ex, &x, &y, &w, &h);   // a pass moved to the output's size (vk_temporal.c)
            if (w < 1) w = 1;
            if (h < 1) h = 1;
            v[i] = (VkViewport){x, y + h, w, -h, ex->depth_range[0], ex->depth_range[1]};   // the y flip: negative height
            vk_tmp_viewport(ex, &v[i]);   // the temporal upscalers' jitter on the scene's draws (vk_temporal.c)
            VkViewport legal = v[i];
            if (!vp_legal(ex, &legal, ex->vp_fix[i])) continue;
            static volatile char said[3];
            static const char *const how[3] = {"no stage applies the difference: bound as it is",
                                               "the geometry stage applies the difference",
                                               "the vertex stage applies the difference"};
            if (!__atomic_exchange_n(&said[fix_on], 1, __ATOMIC_RELAXED))
                rt_log("vk_exec: a viewport past the device's limits (%.0fx%.0f at %.0f,%.0f): %s (stages: vertex%s%s%s)",
                       v[i].width, fabsf(v[i].height), v[i].x, v[i].height < 0 ? v[i].y + v[i].height : v[i].y,
                       how[fix_on], s->tes ? ", tessellation" : "",
                       s->gs ? (gfx_shader_gs_emits(s->gs) ? ", geometry" : ", passthrough geometry") : "",
                       s->mesh || gfx_shader_mesh_kind(s->vs) != GFX_MESH_NONE ? ", mesh" : "");
            if (fix_on)
                v[i] = legal;
            else   // no stage to apply the difference: the game's viewport, as before
                ex->vp_fix[i][0] = ex->vp_fix[i][1] = 1, ex->vp_fix[i][2] = ex->vp_fix[i][3] = 0;
        }
        for (uint32_t i = nvp; i < 16; i++) ex->vp_fix[i][0] = ex->vp_fix[i][1] = 1, ex->vp_fix[i][2] = ex->vp_fix[i][3] = 0;
        vkCmdSetViewportWithCount(cb, nvp, v);
        ex->recorded++;
    }
    if (ex->dirty & VK_EXEC_DIRTY_SCISSOR) {
        VkRect2D r[16];
        for (uint32_t i = 0; i < nvp; i++) r[i] = vk_exec_scissor_i(ex, i);
        vkCmdSetScissorWithCount(cb, nvp, r);
        ex->recorded++;
    }
    if (ex->dirty & VK_EXEC_DIRTY_DEPTH_BIAS) {
        vkCmdSetDepthBias(cb, ex->poly_offset.units, ex->poly_offset.clamp, ex->poly_offset.factor);
        ex->recorded++;
    }
    if (ex->dirty & VK_EXEC_DIRTY_BLEND_CONST) {
        vkCmdSetBlendConstants(cb, ex->blend_color);
        ex->recorded++;
    }
    if (ex->dirty & VK_EXEC_DIRTY_STENCIL) {
        for (int f = 0; f < 2; f++) {
            VkStencilFaceFlags face = f ? VK_STENCIL_FACE_BACK_BIT : VK_STENCIL_FACE_FRONT_BIT;
            vkCmdSetStencilCompareMask(cb, face, ex->st_vmask[f]);
            vkCmdSetStencilWriteMask(cb, face, ex->st_wmask[f]);
            vkCmdSetStencilReference(cb, face, ex->st_ref[f]);
            ex->recorded += 3;
        }
    }
    ex->dirty = 0;
}

uint32_t vk_exec_streams(const VkExec *ex, const VkPipeInfo *info) {
    if (!info) return 0xffff;
    uint32_t m = 0;
    for (int i = 0; i < 16; i++)
        if (info->vs_inputs >> i & 1) {
            va_st a;
            memcpy(&a, &ex->pipe.vattr[i], sizeof a);
            m |= 1u << (a.stream & 15);
        }
    return m;
}

// streams: the ones the draw's attributes read (vk_exec_streams). The others get the zero buffer: they hold whatever an
// earlier draw bound, which made two recordings of the same draw differ (MTF_REUSE check, ru15).
void bind_vertex_buffers(VkExec *ex, uint32_t streams) {
    VkBuffer vb[17];
    VkDeviceSize vo[17], vsz[17], vstr[17];
    int vcls[17] = {0};
    void *vpool[17] = {0};
    int dyn = vk_pipeline_vertex_input_dynamic();
    // A stream whose range is the one its bound buffer was resolved from, with no pool or mirror change since
    // (vk_mem_gen, read before any resolve), resolves to that buffer again: most draws change one stream or none.
    uint64_t gen = vk_mem_gen();
    int same_gen = B.vb_valid && B.vgen == gen;
    uint64_t vsnap_max = seg_cap ? 0 : vk_usnap_vbuf_max();   // MTF_SEG keeps a segment's buffers: not a copy's
    uint32_t vsnap = 0;
    for (int b = 0; b < 17; b++) {
        vb[b] = Z.zbuf, vo[b] = 0, vsz[b] = ZERO_BYTES, vstr[b] = b < 16 ? ex->pipe.vstream[b].stride : 0;
        if (b == VK_PIPE_ZERO_BINDING || !(streams >> b & 1)) continue;
        const NVNbufferRange *r = &ex->vbuf[b];
        VkDescriptorBufferInfo sbi;   // MTF_USNAP_VBUF: the stream as the submit found it
        if (vsnap_max && r->address && r->size && r->size <= vsnap_max && vk_usnap_find(r->address, r->size, 4, &sbi)) {
            vb[b] = sbi.buffer, vo[b] = sbi.offset, vsz[b] = sbi.range, vsnap |= 1u << b;
            continue;
        }
        if (same_gen && B.vin_used >> b & 1 && !(B.vsnap >> b & 1) && B.vin[b].address == r->address && B.vin[b].size == r->size) {
            vb[b] = B.vb[b], vo[b] = B.vo[b], vsz[b] = B.vsz[b], vcls[b] = B.vcls[b], vpool[b] = B.vpool[b];
            continue;
        }
        VkMemSpan sp;
        if (!r->address || !vk_mem_resolve(r->address, 1, &sp)) continue;
        VkBuffer ob = sp.buffer;
        VK_MEM_USE(sp);
        if (seg_cap) {   // MTF_SEG: the buffer the segment's secondary binds
            VkMemSpan o = sp;
            o.buffer = ob;
            seg_cap_span(r->address, &o, sp.buffer);
        }
        uint64_t n = r->size && r->size < sp.avail ? r->size : sp.avail;
        vb[b] = sp.buffer, vo[b] = sp.offset, vsz[b] = n, vcls[b] = sp.cls, vpool[b] = sp.pool;
    }
    memcpy(B.vcls, vcls, sizeof vcls), memcpy(B.vpool, vpool, sizeof vpool);
    memcpy(B.vin, ex->vbuf, sizeof B.vin);
    B.vin_used = streams;
    B.vsnap = vsnap;
    B.vgen = gen;
    // Rebind only the contiguous dirty subrange [first, last] once B.vb_valid is set: most draws change 1-2 streams,
    // and Vulkan leaves bindings outside [first, first+cnt) untouched in the command buffer.
    int first = 0, last = 16;
    if (B.vb_valid) {
        first = 17, last = -1;
        for (int b = 0; b < 17; b++) {
            if (B.vb[b] != vb[b] || B.vo[b] != vo[b] || B.vsz[b] != vsz[b] || (!dyn && B.vstr[b] != vstr[b])) {
                if (first > b) first = b;
                last = b;
            }
        }
        if (last < 0) return;
    }
    uint32_t cnt = (uint32_t)(last - first + 1);
    vkCmdBindVertexBuffers2(ex->cb, (uint32_t)first, cnt, vb + first, vo + first, vsz + first, dyn ? NULL : vstr + first);
    ex->recorded++;
    for (int b = first; b <= last; b++)
        if (vcls[b]) vk_mem_count(vcls[b], VK_MUSE_VB, vsz[b]);
    if (vk_dirty_census)
        for (int b = first; b <= last; b++)
            if (vpool[b]) vk_mem_bound_note(vpool[b]);
    memcpy(B.vb + first, vb + first, cnt * sizeof *vb);
    memcpy(B.vo + first, vo + first, cnt * sizeof *vo);
    memcpy(B.vsz + first, vsz + first, cnt * sizeof *vsz);
    if (!dyn || !B.vb_valid) memcpy(B.vstr + first, vstr + first, cnt * sizeof *vstr);
    B.vb_valid = 1;
}

// ---- feedback loops (vk_exec_draw.c feedback_prepare)

// By-region barrier inside the pass: earlier attachment writes become visible to this draw's fragment shader reads.
void feedback_barrier(VkExec *ex) {
    VkMemoryBarrier2 mb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2,
                           .srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT |
                                           VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                           .srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                           .dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                           .dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
    VkDependencyInfo di = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT,
                           .memoryBarrierCount = 1, .pMemoryBarriers = &mb};
    if (seg_cap) seg_bad(SEGB_FEEDBACK);   // MTF_SEG: no barrier in a secondary of a segment
    vkCmdPipelineBarrier2(ex->cb, &di);
    ex->recorded++;
    ex->fb_dirty = 0;
    vk_exec_frame.fb_barriers++;
}

// Marks the attachments the draw with state s writes: colour targets with a nonzero effective write mask, depth with
// depth writes or the stencil test on.
void feedback_written(VkExec *ex, const VkPipeState *s) {
    if (vk_ctx()->feedback == VK_FEEDBACK_OFF) return;
    ex->fb_dirty |= feedback_wmask(ex, s);
}

uint32_t feedback_wmask(const VkExec *ex, const VkPipeState *s) {
    uint32_t m = ex->depth.image && ((s->ds.dt && s->ds.dw) || s->ds.st) ? 0x100 : 0;
    for (uint32_t i = 0; i < ex->pass_ncolor; i++)
        if (ex->color[i].image && vk_pipeline_target_wmask(s, (int)i)) m |= 1u << i;
    return m;
}
