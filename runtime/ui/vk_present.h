// Vulkan presenter for Android: shows the finished 480x272 (or scaled) CPU frame on the screen without OpenGL ES.
// The game's picture is rasterised by the CPU rasterizer; this only uploads it and blits it to the swapchain with black bars.
// Everything is created lazily and every failure is reported by returning false so the caller can fall back to the EGL path.
#pragma once
#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR 1
#endif
#include <vulkan/vulkan.h>
#include <android/native_window.h>
#include <android/log.h>
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>

namespace vkp {
inline void log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
inline void log(const char* fmt, ...) {
    char b[512];
    va_list ap; va_start(ap, fmt); vsnprintf(b, sizeof(b), fmt, ap); va_end(ap);
    __android_log_write(ANDROID_LOG_INFO, "DragonLR", b);
    printf("vulkan: %s\n", b);
}

struct State {
    VkInstance inst = VK_NULL_HANDLE;
    VkSurfaceKHR surf = VK_NULL_HANDLE;
    VkPhysicalDevice pd = VK_NULL_HANDLE;
    VkDevice dev = VK_NULL_HANDLE;
    VkQueue q = VK_NULL_HANDLE;
    uint32_t qf = 0;
    VkSwapchainKHR sc = VK_NULL_HANDLE;
    std::vector<VkImage> imgs;
    std::vector<VkSemaphore> done;      // one per swapchain image: a present may still wait on it
    VkFormat fmt = VK_FORMAT_UNDEFINED;
    VkExtent2D ext{0, 0};
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer cb = VK_NULL_HANDLE;
    VkSemaphore acq = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkBuffer stg = VK_NULL_HANDLE; VkDeviceMemory stgMem = VK_NULL_HANDLE; void* map = nullptr;
    VkImage canvas = VK_NULL_HANDLE; VkDeviceMemory canvasMem = VK_NULL_HANDLE;
    int cw = 0, ch = 0;
    VkImageLayout canvasLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    bool canvasValid = false;           // the canvas holds a game frame
    bool needSwapchain = false;
    bool ready = false;
    ANativeWindow* win = nullptr;
    char gpu[128] = {};
};
inline State S;

inline uint32_t find_mem(uint32_t bits, VkMemoryPropertyFlags want) {
    VkPhysicalDeviceMemoryProperties mp; vkGetPhysicalDeviceMemoryProperties(S.pd, &mp);
    for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
        if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
    return UINT32_MAX;
}

inline void destroy_swapchain() {
    if (S.dev == VK_NULL_HANDLE) return;
    vkDeviceWaitIdle(S.dev);
    for (VkSemaphore s : S.done) vkDestroySemaphore(S.dev, s, nullptr);
    S.done.clear(); S.imgs.clear();
    if (S.sc != VK_NULL_HANDLE) { vkDestroySwapchainKHR(S.dev, S.sc, nullptr); S.sc = VK_NULL_HANDLE; }
}

inline bool make_swapchain() {
    VkSurfaceCapabilitiesKHR caps;
    if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(S.pd, S.surf, &caps) != VK_SUCCESS) return false;
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(S.pd, S.surf, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> fs(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(S.pd, S.surf, &n, fs.data());
    VkSurfaceFormatKHR pick{VK_FORMAT_UNDEFINED, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    for (auto& f : fs) if (f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) pick = f;
    if (pick.format == VK_FORMAT_UNDEFINED)
        for (auto& f : fs) if (f.format == VK_FORMAT_R8G8B8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) pick = f;
    if (pick.format == VK_FORMAT_UNDEFINED) { log("sin formato UNORM de 8 bits en la superficie"); return false; }
    VkFormatProperties fp; vkGetPhysicalDeviceFormatProperties(S.pd, pick.format, &fp);
    if (!(fp.optimalTilingFeatures & VK_FORMAT_FEATURE_BLIT_DST_BIT)) { log("el formato de la cadena no admite blit"); return false; }
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) { log("la cadena no admite TRANSFER_DST"); return false; }
    VkExtent2D e = caps.currentExtent;
    if (e.width == 0xFFFFFFFFu && S.win) { e.width = (uint32_t)ANativeWindow_getWidth(S.win); e.height = (uint32_t)ANativeWindow_getHeight(S.win); }
    if (e.width == 0 || e.height == 0) return false;   // minimised
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface = S.surf;
    ci.minImageCount = std::min(caps.maxImageCount ? caps.maxImageCount : 8u, std::max(caps.minImageCount, 3u));
    ci.imageFormat = pick.format; ci.imageColorSpace = pick.colorSpace;
    ci.imageExtent = e; ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    // identity: the compositor rotates for us (SUBOPTIMAL is fine); the extent is then already in the window's current orientation
    ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
    ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                      : (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR) ? VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR
                      : VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
    ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    ci.clipped = VK_TRUE;
    VkSwapchainKHR old = S.sc;
    ci.oldSwapchain = old;
    VkSwapchainKHR sc = VK_NULL_HANDLE;
    VkResult r = vkCreateSwapchainKHR(S.dev, &ci, nullptr, &sc);
    if (old != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(S.dev);
        for (VkSemaphore s : S.done) vkDestroySemaphore(S.dev, s, nullptr);
        S.done.clear();
        vkDestroySwapchainKHR(S.dev, old, nullptr);
        S.sc = VK_NULL_HANDLE;
    }
    if (r != VK_SUCCESS) { log("vkCreateSwapchainKHR fallo: %d", (int)r); return false; }
    S.sc = sc; S.fmt = pick.format; S.ext = e;
    uint32_t c = 0;
    vkGetSwapchainImagesKHR(S.dev, S.sc, &c, nullptr);
    S.imgs.assign(c, VK_NULL_HANDLE);
    vkGetSwapchainImagesKHR(S.dev, S.sc, &c, S.imgs.data());
    for (uint32_t i = 0; i < c; i++) {
        VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VkSemaphore s; vkCreateSemaphore(S.dev, &si, nullptr, &s); S.done.push_back(s);
    }
    log("cadena %ux%u, %u imagenes, formato %d, transform actual 0x%x usado 0x%x, alpha 0x%x", e.width, e.height, c, (int)pick.format,
        (unsigned)caps.currentTransform, (unsigned)ci.preTransform, (unsigned)ci.compositeAlpha);
    S.needSwapchain = false;
    return true;
}

inline bool make_canvas(int w, int h) {
    if (S.canvas != VK_NULL_HANDLE || S.stg != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(S.dev);
        if (S.map) { vkUnmapMemory(S.dev, S.stgMem); S.map = nullptr; }
        if (S.stg) vkDestroyBuffer(S.dev, S.stg, nullptr);
        if (S.stgMem) vkFreeMemory(S.dev, S.stgMem, nullptr);
        if (S.canvas) vkDestroyImage(S.dev, S.canvas, nullptr);
        if (S.canvasMem) vkFreeMemory(S.dev, S.canvasMem, nullptr);
        S.stg = VK_NULL_HANDLE; S.stgMem = VK_NULL_HANDLE; S.canvas = VK_NULL_HANDLE; S.canvasMem = VK_NULL_HANDLE;
    }
    VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ii.imageType = VK_IMAGE_TYPE_2D; ii.format = VK_FORMAT_B8G8R8A8_UNORM;
    ii.extent = {(uint32_t)w, (uint32_t)h, 1}; ii.mipLevels = 1; ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT; ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vkCreateImage(S.dev, &ii, nullptr, &S.canvas) != VK_SUCCESS) return false;
    VkMemoryRequirements mr; vkGetImageMemoryRequirements(S.dev, S.canvas, &mr);
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize = mr.size; ai.memoryTypeIndex = find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX) ai.memoryTypeIndex = find_mem(mr.memoryTypeBits, 0);
    if (vkAllocateMemory(S.dev, &ai, nullptr, &S.canvasMem) != VK_SUCCESS) return false;
    vkBindImageMemory(S.dev, S.canvas, S.canvasMem, 0);
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = (VkDeviceSize)w * h * 4; bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT; bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vkCreateBuffer(S.dev, &bi, nullptr, &S.stg) != VK_SUCCESS) return false;
    vkGetBufferMemoryRequirements(S.dev, S.stg, &mr);
    ai.allocationSize = mr.size;
    ai.memoryTypeIndex = find_mem(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (ai.memoryTypeIndex == UINT32_MAX) return false;
    if (vkAllocateMemory(S.dev, &ai, nullptr, &S.stgMem) != VK_SUCCESS) return false;
    vkBindBufferMemory(S.dev, S.stg, S.stgMem, 0);
    if (vkMapMemory(S.dev, S.stgMem, 0, VK_WHOLE_SIZE, 0, &S.map) != VK_SUCCESS) return false;
    S.cw = w; S.ch = h; S.canvasLayout = VK_IMAGE_LAYOUT_UNDEFINED; S.canvasValid = false;
    return true;
}

inline bool make_surface(ANativeWindow* win) {
    if (S.surf != VK_NULL_HANDLE) { destroy_swapchain(); vkDestroySurfaceKHR(S.inst, S.surf, nullptr); S.surf = VK_NULL_HANDLE; }
    S.win = win;
    if (!win) return false;
    VkAndroidSurfaceCreateInfoKHR si{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    si.window = win;
    if (vkCreateAndroidSurfaceKHR(S.inst, &si, nullptr, &S.surf) != VK_SUCCESS) return false;
    VkBool32 ok = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(S.pd, S.qf, S.surf, &ok);
    return ok == VK_TRUE && make_swapchain();
}

inline void barrier(VkCommandBuffer cb, VkImage im, VkImageLayout from, VkImageLayout to, VkAccessFlags sa, VkAccessFlags da,
                    VkPipelineStageFlags ss, VkPipelineStageFlags ds) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask = sa; b.dstAccessMask = da; b.oldLayout = from; b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = im; b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cb, ss, ds, 0, 0, nullptr, 0, nullptr, 1, &b);
}

inline bool init(ANativeWindow* win) {
    S.win = win;
    const char* iext[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "DragonLR"; app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ic{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ic.pApplicationInfo = &app; ic.enabledExtensionCount = 2; ic.ppEnabledExtensionNames = iext;
    if (vkCreateInstance(&ic, nullptr, &S.inst) != VK_SUCCESS) { log("vkCreateInstance fallo"); return false; }
    VkAndroidSurfaceCreateInfoKHR si{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    si.window = win;
    if (vkCreateAndroidSurfaceKHR(S.inst, &si, nullptr, &S.surf) != VK_SUCCESS) { log("no se pudo crear la superficie Vulkan"); return false; }
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(S.inst, &n, nullptr);
    std::vector<VkPhysicalDevice> pds(n);
    vkEnumeratePhysicalDevices(S.inst, &n, pds.data());
    for (VkPhysicalDevice p : pds) {
        uint32_t qn = 0; vkGetPhysicalDeviceQueueFamilyProperties(p, &qn, nullptr);
        std::vector<VkQueueFamilyProperties> qp(qn); vkGetPhysicalDeviceQueueFamilyProperties(p, &qn, qp.data());
        for (uint32_t i = 0; i < qn; i++) {
            VkBool32 pres = VK_FALSE; vkGetPhysicalDeviceSurfaceSupportKHR(p, i, S.surf, &pres);
            if (pres && (qp[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_TRANSFER_BIT))) { S.pd = p; S.qf = i; break; }
        }
        if (S.pd) break;
    }
    if (!S.pd) { log("ninguna GPU Vulkan puede presentar en esta superficie"); return false; }
    VkPhysicalDeviceProperties pp; vkGetPhysicalDeviceProperties(S.pd, &pp);
    snprintf(S.gpu, sizeof(S.gpu), "%s (Vulkan %u.%u)", pp.deviceName, VK_VERSION_MAJOR(pp.apiVersion), VK_VERSION_MINOR(pp.apiVersion));
    float prio = 1.0f;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = S.qf; qi.queueCount = 1; qi.pQueuePriorities = &prio;
    const char* dext[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dc.queueCreateInfoCount = 1; dc.pQueueCreateInfos = &qi; dc.enabledExtensionCount = 1; dc.ppEnabledExtensionNames = dext;
    if (vkCreateDevice(S.pd, &dc, nullptr, &S.dev) != VK_SUCCESS) { log("vkCreateDevice fallo"); return false; }
    vkGetDeviceQueue(S.dev, S.qf, 0, &S.q);
    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pc.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT; pc.queueFamilyIndex = S.qf;
    vkCreateCommandPool(S.dev, &pc, nullptr, &S.pool);
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ca.commandPool = S.pool; ca.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY; ca.commandBufferCount = 1;
    vkAllocateCommandBuffers(S.dev, &ca, &S.cb);
    VkSemaphoreCreateInfo sc{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    vkCreateSemaphore(S.dev, &sc, nullptr, &S.acq);
    VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO}; fc.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    vkCreateFence(S.dev, &fc, nullptr, &S.fence);
    if (!make_swapchain()) return false;
    S.ready = true;
    log("presentador listo en %s", S.gpu);
    return true;
}

// pixels: BGRA bytes (the CPU frame as the game keeps it) or nullptr to show the last frame again. Returns false when nothing was shown.
inline bool present_impl(const uint32_t* pixels, int w, int h) {
    if (!S.ready || S.surf == VK_NULL_HANDLE) return false;
    if (S.needSwapchain || S.sc == VK_NULL_HANDLE) { if (!make_swapchain()) return false; }
    if (pixels && (w != S.cw || h != S.ch || S.canvas == VK_NULL_HANDLE)) { if (w <= 0 || h <= 0 || !make_canvas(w, h)) return false; }
    if (!pixels && !S.canvasValid) return false;
    vkWaitForFences(S.dev, 1, &S.fence, VK_TRUE, UINT64_MAX);
    uint32_t idx = 0;
    VkResult r = vkAcquireNextImageKHR(S.dev, S.sc, UINT64_MAX, S.acq, VK_NULL_HANDLE, &idx);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) { S.needSwapchain = true; return false; }
    if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) return false;
    vkResetFences(S.dev, 1, &S.fence);
    vkResetCommandBuffer(S.cb, 0);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(S.cb, &bi);
    if (pixels) {
        // the game's frame has no meaningful alpha (often 0): force it opaque, the swapchain may use INHERIT/premultiplied alpha
        {
            uint32_t* d = (uint32_t*)S.map;
            const size_t cnt = (size_t)S.cw * S.ch;
            for (size_t i = 0; i < cnt; i++) d[i] = pixels[i] | 0xFF000000u;
        }
        barrier(S.cb, S.canvas, S.canvasLayout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        VkBufferImageCopy bc{}; bc.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        bc.imageExtent = {(uint32_t)S.cw, (uint32_t)S.ch, 1};
        vkCmdCopyBufferToImage(S.cb, S.stg, S.canvas, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bc);
        barrier(S.cb, S.canvas, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
                VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
        S.canvasLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; S.canvasValid = true;
    }
    VkImage im = S.imgs[idx];
    barrier(S.cb, im, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkClearColorValue black{}; black.float32[3] = 1.0f; VkImageSubresourceRange rng{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(S.cb, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &rng);
    // keep the picture's aspect ratio
    int dw = (int)S.ext.width, dh = (int)S.ext.height, dx = 0, dy = 0;
    long long lhs = (long long)dw * S.ch, rhs = (long long)dh * S.cw;
    if (lhs > rhs) { int nw = (int)(rhs / S.ch); dx = (dw - nw) / 2; dw = nw; }
    else if (lhs < rhs) { int nh = (int)(lhs / S.cw); dy = (dh - nh) / 2; dh = nh; }
    VkImageBlit bl{};
    bl.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}; bl.dstSubresource = bl.srcSubresource;
    bl.srcOffsets[1] = {S.cw, S.ch, 1};
    bl.dstOffsets[0] = {dx, dy, 0}; bl.dstOffsets[1] = {dx + dw, dy + dh, 1};
    vkCmdBlitImage(S.cb, S.canvas, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_LINEAR);
    barrier(S.cb, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0,
            VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
    vkEndCommandBuffer(S.cb);
    VkPipelineStageFlags wait = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo sb{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    sb.waitSemaphoreCount = 1; sb.pWaitSemaphores = &S.acq; sb.pWaitDstStageMask = &wait;
    sb.commandBufferCount = 1; sb.pCommandBuffers = &S.cb;
    sb.signalSemaphoreCount = 1; sb.pSignalSemaphores = &S.done[idx];
    if (vkQueueSubmit(S.q, 1, &sb, S.fence) != VK_SUCCESS) return false;
    VkPresentInfoKHR pi{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    pi.waitSemaphoreCount = 1; pi.pWaitSemaphores = &S.done[idx]; pi.swapchainCount = 1; pi.pSwapchains = &S.sc; pi.pImageIndices = &idx;
    r = vkQueuePresentKHR(S.q, &pi);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) { S.needSwapchain = true; return false; }
    return r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR;
}

// a new ANativeWindow (the app came back): new surface + swapchain; the canvas keeps the last frame
inline bool set_window(ANativeWindow* win) {
    if (!S.ready) return false;
    if (!make_surface(win)) { S.needSwapchain = true; return false; }
    return true;
}

inline void shutdown() {
    if (S.dev != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(S.dev);
        destroy_swapchain();
        if (S.map) vkUnmapMemory(S.dev, S.stgMem);
        if (S.stg) vkDestroyBuffer(S.dev, S.stg, nullptr);
        if (S.stgMem) vkFreeMemory(S.dev, S.stgMem, nullptr);
        if (S.canvas) vkDestroyImage(S.dev, S.canvas, nullptr);
        if (S.canvasMem) vkFreeMemory(S.dev, S.canvasMem, nullptr);
        if (S.fence) vkDestroyFence(S.dev, S.fence, nullptr);
        if (S.acq) vkDestroySemaphore(S.dev, S.acq, nullptr);
        if (S.pool) vkDestroyCommandPool(S.dev, S.pool, nullptr);
        vkDestroyDevice(S.dev, nullptr);
    }
    if (S.inst != VK_NULL_HANDLE) {
        if (S.surf) vkDestroySurfaceKHR(S.inst, S.surf, nullptr);
        vkDestroyInstance(S.inst, nullptr);
    }
    S = State{};
}
} // namespace vkp

namespace vkp {
// same as present_impl, but reports the first failures and the first success so the log shows what happened
inline bool present(const uint32_t* pixels, int w, int h) {
    static int fails = 0, oks = 0;
    bool r = present_impl(pixels, w, h);
    if (r) { if (oks++ == 0) log("primer cuadro presentado (%dx%d, lienzo %dx%d, cadena %ux%u)", w, h, S.cw, S.ch, S.ext.width, S.ext.height); }
    else if (pixels && fails++ < 8) log("present fallo (cuadro %dx%d, swapchain %d, superficie %d, necesita cadena %d)", w, h, S.sc != VK_NULL_HANDLE, S.surf != VK_NULL_HANDLE, (int)S.needSwapchain);
    return r;
}
}
