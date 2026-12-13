#include "knit/vulkan/Renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "knit/Font.hpp"

namespace knit::vulkan {

namespace {

constexpr std::uint32_t kVertSpv[] =
#include "ui.vert.inl"
    ;
constexpr std::uint32_t kFragSpv[] =
#include "ui.frag.inl"
    ;

constexpr VkDeviceSize kMinVertexBytes = 64 * 1024;
constexpr VkDeviceSize kMinIndexBytes = 64 * 1024;
constexpr std::uint32_t kMaxTextures = 1024;

void check(VkResult r, const char* what) {
    if (r != VK_SUCCESS) throw std::runtime_error(std::string("knit::vulkan: ") + what + " failed (VkResult " + std::to_string(r) + ")");
}

bool isSrgb(VkFormat f) {
    switch (f) {
    case VK_FORMAT_B8G8R8A8_SRGB:
    case VK_FORMAT_R8G8B8A8_SRGB:
    case VK_FORMAT_A8B8G8R8_SRGB_PACK32:
    case VK_FORMAT_B8G8R8_SRGB:
    case VK_FORMAT_R8G8B8_SRGB: return true;
    default: return false;
    }
}

VkDeviceSize grow(VkDeviceSize needed, VkDeviceSize minimum) {
    VkDeviceSize size = minimum;
    while (size < needed) size *= 2;
    return size;
}

struct PushConstants {
    float scale[2];
    float translate[2];
};

} // namespace

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    VkDeviceSize size = 0;
};

struct Texture {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    bool owned = false; ///< image/memory/view belong to the renderer
    std::uint32_t width = 0, height = 0;
};

struct FrameResources {
    Buffer vertices;
    Buffer indices;
    Buffer staging; ///< atlas uploads
};

struct Renderer::Impl {
    InitInfo info;
    VkPhysicalDeviceMemoryProperties memProps{};
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkSampler sampler = VK_NULL_HANDLE;
    VkCommandPool uploadPool = VK_NULL_HANDLE;
    std::vector<FrameResources> frames;

    Texture atlas;
    std::uint64_t atlasVersion = 0;
    std::unordered_map<TextureId, Texture> textures;
    TextureId nextId = 1; // 0 is the font atlas

    struct Retired {
        std::uint64_t frame;
        Texture texture;
    };
    std::vector<Retired> graveyard;
    std::uint64_t frameCounter = 0;
    std::uint32_t drawCalls = 0;

    // --- Resources -----------------------------------------------------------------------------
    std::uint32_t memoryType(std::uint32_t bits, VkMemoryPropertyFlags props) const {
        for (std::uint32_t i = 0; i < memProps.memoryTypeCount; ++i)
            if ((bits & (1u << i)) && (memProps.memoryTypes[i].propertyFlags & props) == props) return i;
        throw std::runtime_error("knit::vulkan: no suitable memory type");
    }

    Buffer createBuffer(VkDeviceSize size, VkBufferUsageFlags usage) {
        Buffer b;
        b.size = size;
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = size;
        bi.usage = usage;
        bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(vkCreateBuffer(info.device, &bi, nullptr, &b.buffer), "vkCreateBuffer");
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(info.device, b.buffer, &req);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        check(vkAllocateMemory(info.device, &ai, nullptr, &b.memory), "vkAllocateMemory (buffer)");
        check(vkBindBufferMemory(info.device, b.buffer, b.memory, 0), "vkBindBufferMemory");
        check(vkMapMemory(info.device, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped), "vkMapMemory");
        return b;
    }

    void destroyBuffer(Buffer& b) {
        if (b.buffer) vkDestroyBuffer(info.device, b.buffer, nullptr);
        if (b.memory) vkFreeMemory(info.device, b.memory, nullptr); // unmaps implicitly
        b = {};
    }

    /// Grows `b` to hold `needed` bytes. Only call for a frame whose fence was waited.
    void ensure(Buffer& b, VkDeviceSize needed, VkDeviceSize minimum, VkBufferUsageFlags usage) {
        if (b.buffer && b.size >= needed) return;
        destroyBuffer(b);
        b = createBuffer(grow(needed, minimum), usage);
    }

    VkDescriptorSet allocateSet(VkImageView view, VkSampler s, VkImageLayout layout) {
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = pool;
        ai.descriptorSetCount = 1;
        ai.pSetLayouts = &setLayout;
        VkDescriptorSet set = VK_NULL_HANDLE;
        check(vkAllocateDescriptorSets(info.device, &ai, &set), "vkAllocateDescriptorSets");
        VkDescriptorImageInfo ii{s ? s : sampler, view, layout};
        VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w.dstSet = set;
        w.descriptorCount = 1;
        w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w.pImageInfo = &ii;
        vkUpdateDescriptorSets(info.device, 1, &w, 0, nullptr);
        return set;
    }

    Texture createImage(std::uint32_t width, std::uint32_t height) {
        Texture t;
        t.owned = true;
        t.width = width;
        t.height = height;
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ii.imageType = VK_IMAGE_TYPE_2D;
        ii.format = VK_FORMAT_R8G8B8A8_UNORM;
        ii.extent = {width, height, 1};
        ii.mipLevels = 1;
        ii.arrayLayers = 1;
        ii.samples = VK_SAMPLE_COUNT_1_BIT;
        ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        check(vkCreateImage(info.device, &ii, nullptr, &t.image), "vkCreateImage");
        VkMemoryRequirements req;
        vkGetImageMemoryRequirements(info.device, t.image, &req);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(info.device, &ai, nullptr, &t.memory), "vkAllocateMemory (image)");
        check(vkBindImageMemory(info.device, t.image, t.memory, 0), "vkBindImageMemory");
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = t.image;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = VK_FORMAT_R8G8B8A8_UNORM;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        check(vkCreateImageView(info.device, &vi, nullptr, &t.view), "vkCreateImageView");
        t.set = allocateSet(t.view, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        return t;
    }

    void destroy(Texture& t) {
        if (t.set) vkFreeDescriptorSets(info.device, pool, 1, &t.set);
        if (t.owned) {
            if (t.view) vkDestroyImageView(info.device, t.view, nullptr);
            if (t.image) vkDestroyImage(info.device, t.image, nullptr);
            if (t.memory) vkFreeMemory(info.device, t.memory, nullptr);
        }
        t = {};
    }

    void retire(Texture& t) {
        if (t.set || t.image) graveyard.push_back({frameCounter, t});
        t = {};
    }

    /// Frees retired textures that no frame in flight can still reference.
    void collect() {
        std::erase_if(graveyard, [&](Retired& r) {
            if (frameCounter < r.frame + info.framesInFlight) return false;
            destroy(r.texture);
            return true;
        });
    }

    /// Records an upload of `pixels` into `t` through `staging` (layout: `from` → shader read).
    static void recordUpload(VkCommandBuffer cmd, const Texture& t, const Buffer& staging, VkImageLayout from) {
        VkImageMemoryBarrier toDst{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        toDst.srcAccessMask = 0;
        toDst.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        toDst.oldLayout = from;
        toDst.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toDst.srcQueueFamilyIndex = toDst.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toDst.image = t.image;
        toDst.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        // Earlier frames may still sample the image: wait for their fragment work (WAR).
        const VkPipelineStageFlags srcStage =
            from == VK_IMAGE_LAYOUT_UNDEFINED ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        vkCmdPipelineBarrier(cmd, srcStage, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &toDst);

        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {t.width, t.height, 1};
        vkCmdCopyBufferToImage(cmd, staging.buffer, t.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

        VkImageMemoryBarrier toRead = toDst;
        toRead.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        toRead.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        toRead.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toRead.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                             &toRead);
    }

    VkShaderModule shader(const std::uint32_t* code, std::size_t bytes) const {
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize = bytes;
        ci.pCode = code;
        VkShaderModule mod = VK_NULL_HANDLE;
        check(vkCreateShaderModule(info.device, &ci, nullptr, &mod), "vkCreateShaderModule");
        return mod;
    }

    void createPipeline() {
        VkShaderModule vert = shader(kVertSpv, sizeof kVertSpv);
        VkShaderModule frag = shader(kFragSpv, sizeof kFragSpv);

        const VkBool32 linear = isSrgb(info.colorFormat) ? VK_TRUE : VK_FALSE;
        const VkSpecializationMapEntry entry{0, 0, sizeof(VkBool32)};
        const VkSpecializationInfo spec{1, &entry, sizeof linear, &linear};

        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vert;
        stages[0].pName = "main";
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = frag;
        stages[1].pName = "main";
        stages[1].pSpecializationInfo = &spec;

        const VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
        const VkVertexInputAttributeDescription attrs[7] = {
            {0, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, pos))},
            {1, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, uv))},
            {2, 0, VK_FORMAT_R8G8B8A8_UNORM, static_cast<std::uint32_t>(offsetof(Vertex, color))},
            {3, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, shapePos))},
            {4, 0, VK_FORMAT_R32G32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, shapeHalfSize))},
            {5, 0, VK_FORMAT_R32G32B32A32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, cornerRadii))},
            {6, 0, VK_FORMAT_R32_SFLOAT, static_cast<std::uint32_t>(offsetof(Vertex, border))},
        };
        VkPipelineVertexInputStateCreateInfo vertexInput{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vertexInput.vertexBindingDescriptionCount = 1;
        vertexInput.pVertexBindingDescriptions = &binding;
        vertexInput.vertexAttributeDescriptionCount = 7;
        vertexInput.pVertexAttributeDescriptions = attrs;

        VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = VK_CULL_MODE_NONE;
        raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        raster.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo multisample{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        multisample.rasterizationSamples = info.samples;
        VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};

        VkPipelineColorBlendAttachmentState blendAttachment{};
        blendAttachment.blendEnable = VK_TRUE;
        blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA; // straight alpha
        blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
        blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;
        blendAttachment.colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend.attachmentCount = 1;
        blend.pAttachments = &blendAttachment;

        const VkDynamicState dynamicStates[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = dynamicStates;

        VkPipelineRenderingCreateInfo rendering{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rendering.colorAttachmentCount = 1;
        rendering.pColorAttachmentFormats = &info.colorFormat;

        VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pi.pNext = &rendering;
        pi.stageCount = 2;
        pi.pStages = stages;
        pi.pVertexInputState = &vertexInput;
        pi.pInputAssemblyState = &assembly;
        pi.pViewportState = &viewport;
        pi.pRasterizationState = &raster;
        pi.pMultisampleState = &multisample;
        pi.pDepthStencilState = &depth;
        pi.pColorBlendState = &blend;
        pi.pDynamicState = &dynamic;
        pi.layout = pipelineLayout;
        const VkResult r = vkCreateGraphicsPipelines(info.device, VK_NULL_HANDLE, 1, &pi, nullptr, &pipeline);
        vkDestroyShaderModule(info.device, vert, nullptr);
        vkDestroyShaderModule(info.device, frag, nullptr);
        check(r, "vkCreateGraphicsPipelines");
    }
};

// ---- Renderer ---------------------------------------------------------------------------------------

Renderer::Renderer(const InitInfo& info) : m(std::make_unique<Impl>()) {
    if (!info.device || !info.physicalDevice || !info.queue || info.framesInFlight == 0)
        throw std::invalid_argument("knit::vulkan::Renderer: device, physicalDevice, queue and framesInFlight are required");
    m->info = info;
    VkDevice dev = info.device;
    vkGetPhysicalDeviceMemoryProperties(info.physicalDevice, &m->memProps);

    VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    sl.bindingCount = 1;
    sl.pBindings = &binding;
    check(vkCreateDescriptorSetLayout(dev, &sl, nullptr, &m->setLayout), "vkCreateDescriptorSetLayout");

    const VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(PushConstants)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &m->setLayout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &range;
    check(vkCreatePipelineLayout(dev, &pl, nullptr, &m->pipelineLayout), "vkCreatePipelineLayout");

    const VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, kMaxTextures};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    dp.maxSets = kMaxTextures;
    dp.poolSizeCount = 1;
    dp.pPoolSizes = &poolSize;
    check(vkCreateDescriptorPool(dev, &dp, nullptr, &m->pool), "vkCreateDescriptorPool");

    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = VK_FILTER_LINEAR;
    si.minFilter = VK_FILTER_LINEAR;
    si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = 0.0f;
    check(vkCreateSampler(dev, &si, nullptr, &m->sampler), "vkCreateSampler");

    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cp.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    cp.queueFamilyIndex = info.queueFamily;
    check(vkCreateCommandPool(dev, &cp, nullptr, &m->uploadPool), "vkCreateCommandPool");

    m->frames.resize(info.framesInFlight);
    m->createPipeline();
}

Renderer::~Renderer() {
    VkDevice dev = m->info.device;
    for (auto& r : m->graveyard) m->destroy(r.texture);
    for (auto& [id, t] : m->textures) m->destroy(t);
    m->destroy(m->atlas);
    for (FrameResources& f : m->frames) {
        m->destroyBuffer(f.vertices);
        m->destroyBuffer(f.indices);
        m->destroyBuffer(f.staging);
    }
    vkDestroyCommandPool(dev, m->uploadPool, nullptr);
    vkDestroySampler(dev, m->sampler, nullptr);
    vkDestroyDescriptorPool(dev, m->pool, nullptr);
    vkDestroyPipeline(dev, m->pipeline, nullptr);
    vkDestroyPipelineLayout(dev, m->pipelineLayout, nullptr);
    vkDestroyDescriptorSetLayout(dev, m->setLayout, nullptr);
}

void Renderer::prepare(VkCommandBuffer cmd, std::uint32_t frame, const DrawData& data) {
    Impl& s = *m;
    ++s.frameCounter;
    s.collect();
    FrameResources& f = s.frames[frame % s.frames.size()];

    // Geometry: all lists back to back in this frame's host-visible buffers.
    const std::size_t vertexCount = data.totalVertices(), indexCount = data.totalIndices();
    if (indexCount > 0) {
        s.ensure(f.vertices, vertexCount * sizeof(Vertex), kMinVertexBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        s.ensure(f.indices, indexCount * sizeof(std::uint32_t), kMinIndexBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
        auto* v = static_cast<Vertex*>(f.vertices.mapped);
        auto* i = static_cast<std::uint32_t*>(f.indices.mapped);
        for (const DrawList* list : data.lists) {
            std::memcpy(v, list->vertices().data(), list->vertices().size_bytes());
            std::memcpy(i, list->indices().data(), list->indices().size_bytes());
            v += list->vertices().size();
            i += list->indices().size();
        }
    }

    // Font atlas: (re)create when it grew, upload when its pixels changed.
    if (data.atlas && data.atlas->version() != s.atlasVersion) {
        const FontAtlas& a = *data.atlas;
        const auto w = static_cast<std::uint32_t>(a.width()), h = static_cast<std::uint32_t>(a.height());
        VkImageLayout from = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        if (!s.atlas.image || s.atlas.width != w || s.atlas.height != h) {
            s.retire(s.atlas); // frames in flight may still sample the old one
            s.atlas = s.createImage(w, h);
            from = VK_IMAGE_LAYOUT_UNDEFINED;
        }
        const VkDeviceSize bytes = VkDeviceSize{w} * h * 4;
        s.ensure(f.staging, bytes, 256 * 1024, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        std::memcpy(f.staging.mapped, a.pixels().data(), static_cast<std::size_t>(bytes));
        Impl::recordUpload(cmd, s.atlas, f.staging, from);
        s.atlasVersion = a.version();
    }
}

void Renderer::render(VkCommandBuffer cmd, std::uint32_t frame, const DrawData& data) {
    Impl& s = *m;
    s.drawCalls = 0;
    if (data.totalIndices() == 0 || data.displaySize.x <= 0.0f || data.displaySize.y <= 0.0f) return;
    FrameResources& f = s.frames[frame % s.frames.size()];
    const float w = data.displaySize.x, h = data.displaySize.y;

    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipeline);
    const VkViewport viewport{0.0f, 0.0f, w, h, 0.0f, 1.0f};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    const PushConstants pc{{2.0f / w, 2.0f / h}, {-1.0f, -1.0f}};
    vkCmdPushConstants(cmd, s.pipelineLayout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof pc, &pc);
    const VkDeviceSize zero = 0;
    vkCmdBindVertexBuffers(cmd, 0, 1, &f.vertices.buffer, &zero);
    vkCmdBindIndexBuffer(cmd, f.indices.buffer, 0, VK_INDEX_TYPE_UINT32);

    const Rect screen{{0, 0}, {w, h}};
    VkDescriptorSet bound = VK_NULL_HANDLE;
    std::uint32_t vertexBase = 0, indexBase = 0;
    for (const DrawList* list : data.lists) {
        for (const DrawCmd& dc : list->commands()) {
            const Rect clip = dc.clip.intersect(screen);
            if (clip.empty()) continue;
            VkDescriptorSet set = VK_NULL_HANDLE;
            if (dc.texture == kAtlasTexture) set = s.atlas.set;
            else if (auto it = s.textures.find(dc.texture); it != s.textures.end()) set = it->second.set;
            if (!set) continue; // unknown texture: skip rather than crash
            if (set != bound) {
                vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.pipelineLayout, 0, 1, &set, 0, nullptr);
                bound = set;
            }
            const float x0 = std::floor(clip.min.x), y0 = std::floor(clip.min.y);
            const VkRect2D scissor{{static_cast<std::int32_t>(x0), static_cast<std::int32_t>(y0)},
                                   {static_cast<std::uint32_t>(std::ceil(clip.max.x) - x0), static_cast<std::uint32_t>(std::ceil(clip.max.y) - y0)}};
            vkCmdSetScissor(cmd, 0, 1, &scissor);
            vkCmdDrawIndexed(cmd, dc.indexCount, 1, indexBase + dc.indexOffset, static_cast<std::int32_t>(vertexBase), 0);
            ++s.drawCalls;
        }
        vertexBase += static_cast<std::uint32_t>(list->vertices().size());
        indexBase += static_cast<std::uint32_t>(list->indices().size());
    }
}

TextureId Renderer::createTexture(const void* rgba, std::uint32_t width, std::uint32_t height) {
    Impl& s = *m;
    if (!rgba || width == 0 || height == 0) throw std::invalid_argument("knit::vulkan::createTexture: empty image");
    Texture t = s.createImage(width, height);
    Buffer staging = s.createBuffer(VkDeviceSize{width} * height * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    std::memcpy(staging.mapped, rgba, static_cast<std::size_t>(staging.size));

    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = s.uploadPool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    check(vkAllocateCommandBuffers(s.info.device, &ai, &cmd), "vkAllocateCommandBuffers");
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(cmd, &bi);
    Impl::recordUpload(cmd, t, staging, VK_IMAGE_LAYOUT_UNDEFINED);
    vkEndCommandBuffer(cmd);

    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence fence = VK_NULL_HANDLE;
    check(vkCreateFence(s.info.device, &fi, nullptr, &fence), "vkCreateFence");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    const VkResult r = vkQueueSubmit(s.info.queue, 1, &submit, fence);
    if (r == VK_SUCCESS) vkWaitForFences(s.info.device, 1, &fence, VK_TRUE, UINT64_MAX);
    vkDestroyFence(s.info.device, fence, nullptr);
    vkFreeCommandBuffers(s.info.device, s.uploadPool, 1, &cmd);
    s.destroyBuffer(staging);
    if (r != VK_SUCCESS) {
        s.destroy(t);
        check(r, "vkQueueSubmit (texture upload)");
    }
    const TextureId id = s.nextId++;
    s.textures.emplace(id, t);
    return id;
}

TextureId Renderer::registerTexture(VkImageView view, VkSampler sampler, VkImageLayout layout) {
    Impl& s = *m;
    Texture t;
    t.view = view;
    t.set = s.allocateSet(view, sampler, layout);
    const TextureId id = s.nextId++;
    s.textures.emplace(id, t);
    return id;
}

void Renderer::destroyTexture(TextureId id) {
    auto it = m->textures.find(id);
    if (it == m->textures.end()) return;
    m->retire(it->second);
    m->textures.erase(it);
}

std::uint32_t Renderer::lastDrawCalls() const noexcept { return m->drawCalls; }

} // namespace knit::vulkan
