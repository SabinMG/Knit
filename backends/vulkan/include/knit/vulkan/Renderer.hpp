#pragma once

#if defined(KNIT_VULKAN_USE_VOLK)
#include <volk.h>
#else
#include <vulkan/vulkan.h>
#endif

#include <cstdint>
#include <memory>

#include "knit/DrawList.hpp"

namespace knit::vulkan {

/// What the renderer needs from the application. It never creates the instance, device or
/// swapchain: it records into the command buffers the application gives it.
struct InitInfo {
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;   ///< used only by createTexture() uploads
    std::uint32_t queueFamily = 0;
    VkFormat colorFormat = VK_FORMAT_B8G8R8A8_UNORM; ///< the render target the UI draws into
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    std::uint32_t framesInFlight = 2;
};

/// Draws knit::DrawData with Vulkan 1.3 dynamic rendering (the `dynamicRendering` feature must be
/// enabled; no VkRenderPass is involved).
///
/// Per frame, with `frame` in [0, framesInFlight) and that frame's fence already waited:
///
///     renderer.prepare(cmd, frame, drawData);   // outside rendering: buffer writes, atlas upload
///     vkCmdBeginRendering(cmd, ...);            // the application's pass, colorFormat target
///     renderer.render(cmd, frame, drawData);
///     vkCmdEndRendering(cmd);
///
/// Colour target: a *_UNORM format blends in sRGB space like other UIs (recommended). With an
/// *_SRGB format the shader decodes colours first, so they still come out right.
///
/// Threading: one renderer per device and thread. Destroy it only after the device is idle.
class Renderer {
public:
    explicit Renderer(const InitInfo& info);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    /// Copies vertices/indices into this frame's buffers and records the font atlas upload when
    /// FontAtlas::version() changed. Must be recorded outside vkCmdBeginRendering.
    void prepare(VkCommandBuffer cmd, std::uint32_t frame, const DrawData& data);
    /// Records the draws. Call inside a dynamic rendering pass whose colour attachment matches
    /// InitInfo::colorFormat and whose size is DrawData::displaySize.
    void render(VkCommandBuffer cmd, std::uint32_t frame, const DrawData& data);

    /// Uploads an RGBA8 (bytes R,G,B,A) image owned by the renderer; blocks until uploaded.
    /// Use the returned id with DrawList::image() or an Image widget (Image::setTexture).
    TextureId createTexture(const void* rgba, std::uint32_t width, std::uint32_t height);
    /// Makes an application image drawable (e.g. a 3D viewport render target). The view must
    /// stay valid, and be in `layout` whenever the UI is drawn. `sampler` null = linear clamp.
    TextureId registerTexture(VkImageView view, VkSampler sampler = VK_NULL_HANDLE,
                              VkImageLayout layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    /// Releases a texture once no frame in flight can still use it.
    void destroyTexture(TextureId id);

    /// Draw calls recorded by the last render().
    [[nodiscard]] std::uint32_t lastDrawCalls() const noexcept;

    struct Impl;

private:
    std::unique_ptr<Impl> m;
};

} // namespace knit::vulkan
