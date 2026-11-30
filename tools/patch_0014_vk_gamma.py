r"""SDK patch 0014, Vulkan renderer, our sdk copy only: the gamma ramp and the brightness setting, as Direct3D 12 does
them. SetGamma was a stub ("not done yet"), so on Vulkan the game's fades through its ramp and [graphics] brightness
did nothing. Now the front buffer goes through a 256-entry lookup (B8G8R8A8, one texel per entry, each channel its
own ramp, brightness applied as D3D12's Brighten) in a full-screen pass before it is blitted to the screen; with an
identity lookup (no ramp, brightness 1) the pass is skipped and nothing changes.
Usage: python patch_0014_vk_gamma.py <sdk/runtime> [--check]"""
import os, sys

SHADER = r'''
// the gamma ramp (patch 0014): the front buffer through the 256-entry lookup, texel for texel
constexpr const char* kGammaHlsl = R"(
[[vk::binding(0)]] Texture2D<float4> src;
[[vk::binding(1)]] Texture2D<float4> lut;
float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 p = float2((id << 1) & 2, id & 2);
    return float4(p * 2 - 1, 0, 1);
}
float4 ps(float4 pos : SV_Position) : SV_Target {
    float4 c = src.Load(int3(int2(pos.xy), 0));
    int3 i = int3(saturate(c.rgb) * 255.0 + 0.5);
    return float4(lut.Load(int3(i.r, 0, 0)).r, lut.Load(int3(i.g, 0, 0)).g, lut.Load(int3(i.b, 0, 0)).b, c.a);
}
)";

'''

METHODS = r'''
// SetGamma (patch 0014): the ramp as the console's D3DGAMMARAMP (red, green, blue, 256 bytes each)
void VkBackend::SetGamma(const uint8_t* ramp) {
    std::memcpy(ramp_, ramp, sizeof(ramp_));
    ramp_set_ = true;
    ramp_dirty_ = true;
}

// the brightness setting through the ramp, as D3D12's Brighten
uint8_t VkBackend::Brighten(uint8_t v) const {
    float b = app::Get().brightness;
    if (b > 0.999f && b < 1.001f) return v;
    return uint8_t(std::lround(255.0f * std::pow(v / 255.0f, 1.0f / std::clamp(b, 0.5f, 2.0f))));
}

// the front buffer through the gamma lookup into gamma_t_ (its size), or the front buffer itself when the lookup is
// the identity or the pass can't run (no dynamic rendering, an image or pipeline that could not be made)
VkBackend::Target* VkBackend::GammaPass(Target* front) {
    if (!front || front->depth || !dynamic_rendering_ || !vkCmdBeginRenderingKHR) return front;
    float b = app::Get().brightness;
    if (b != brightness_) {
        brightness_ = b;
        ramp_dirty_ = true;
    }
    if (!lut_.image) {
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = kColorFormat;
        ci.extent = {256, 1, 1};
        ci.mipLevels = ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (!MakeImage(lut_, ci, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT)) {
            LOG_FIRST(2, "vulkan: the gamma lookup could not be made");
            return front;
        }
        ramp_dirty_ = true;
    }
    if (ramp_dirty_) {
        uint8_t lut[1024];
        bool identity = true;
        for (int i = 0; i < 256; i++) {
            uint8_t r = ramp_set_ ? ramp_[i] : uint8_t(i);
            uint8_t g = ramp_set_ ? ramp_[256 + i] : uint8_t(i);
            uint8_t bl = ramp_set_ ? ramp_[512 + i] : uint8_t(i);
            uint8_t* p = lut + i * 4;
            p[0] = Brighten(bl);
            p[1] = Brighten(g);
            p[2] = Brighten(r);
            p[3] = 255;
            identity &= p[0] == i && p[1] == i && p[2] == i;
        }
        gamma_ = !identity;
        if (gamma_) {
            VkDeviceSize off;
            uint8_t* cpu;
            if (!Upload(sizeof(lut), 16, false, off, cpu)) return front;  // tried again next frame
            std::memcpy(cpu, lut, sizeof(lut));
            VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            Barrier(lut_.image, all, lut_.layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy c{};
            c.bufferOffset = off;
            c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            c.imageExtent = {256, 1, 1};
            vkCmdCopyBufferToImage(Cmd(), frames_[frame_].upload, lut_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
            Barrier(lut_.image, all, lut_.layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        ramp_dirty_ = false;
    }
    if (!gamma_) return front;
    // the output, at the front buffer's size
    if (!gamma_t_.image || gamma_t_.w != front->w || gamma_t_.h != front->h) {
        Image old;
        old.image = gamma_t_.image;
        old.memory = gamma_t_.memory;
        old.view = gamma_t_.view;
        Retire(old);
        gamma_t_ = Target{};
        Image im;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = kColorFormat;
        ci.extent = {front->w, front->h, 1};
        ci.mipLevels = ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (!MakeImage(im, ci, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_ASPECT_COLOR_BIT)) {
            LOG_FIRST(2, "vulkan: the gamma pass's %ux%u image could not be made", front->w, front->h);
            return front;
        }
        gamma_t_.image = im.image;
        gamma_t_.memory = im.memory;
        gamma_t_.view = im.view;
        gamma_t_.w = front->w;
        gamma_t_.h = front->h;
        gamma_t_.gw = front->gw;
        gamma_t_.gh = front->gh;
    }
    if (!gamma_pipe_) {
        VkDescriptorSetLayoutBinding bd[2]{};
        for (uint32_t i = 0; i < 2; i++) {
            bd[i].binding = i;
            bd[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            bd[i].descriptorCount = 1;
            bd[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        }
        VkDescriptorSetLayoutCreateInfo sli{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        sli.bindingCount = 2;
        sli.pBindings = bd;
        if (!gamma_set_layout_ && vkCreateDescriptorSetLayout(device_, &sli, nullptr, &gamma_set_layout_) != VK_SUCCESS)
            return front;
        VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        li.setLayoutCount = 1;
        li.pSetLayouts = &gamma_set_layout_;
        if (!gamma_layout_ && vkCreatePipelineLayout(device_, &li, nullptr, &gamma_layout_) != VK_SUCCESS) return front;
        VkShaderModule vs = ShaderModule(0x6A44A000ull, kGammaHlsl, spirv::Stage::Vertex, "vs");
        VkShaderModule ps = ShaderModule(0x6A44A001ull, kGammaHlsl, spirv::Stage::Pixel, "ps");
        if (!vs || !ps) {
            LOG_FIRST(2, "vulkan: the gamma pass's shaders did not compile");
            return front;
        }
        VkPipelineShaderStageCreateInfo st[2]{};
        st[0] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_VERTEX_BIT, vs, "vs", nullptr};
        st[1] = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, ps, "ps", nullptr};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.cullMode = VK_CULL_MODE_NONE;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState cba{};
        cba.colorWriteMask = 0xF;
        VkPipelineColorBlendStateCreateInfo bs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        bs.attachmentCount = 1;
        bs.pAttachments = &cba;
        VkDynamicState dyn[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 2;
        dy.pDynamicStates = dyn;
        VkFormat color_fmt = kColorFormat;
        VkPipelineRenderingCreateInfoKHR ri{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR};
        ri.colorAttachmentCount = 1;
        ri.pColorAttachmentFormats = &color_fmt;
        VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pi.pNext = &ri;
        pi.stageCount = 2;
        pi.pStages = st;
        pi.pVertexInputState = &vi;
        pi.pInputAssemblyState = &ia;
        pi.pViewportState = &vp;
        pi.pRasterizationState = &rs;
        pi.pMultisampleState = &ms;
        pi.pColorBlendState = &bs;
        pi.pDynamicState = &dy;
        pi.layout = gamma_layout_;
        if (vkCreateGraphicsPipelines(device_, pipe_cache_, 1, &pi, nullptr, &gamma_pipe_) != VK_SUCCESS) {
            gamma_pipe_ = VK_NULL_HANDLE;
            LOG_FIRST(2, "vulkan: the gamma pass's pipeline could not be made");
            return front;
        }
    }
    Frame& f = frames_[frame_];
    VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dai.descriptorPool = f.sets;
    dai.descriptorSetCount = 1;
    dai.pSetLayouts = &gamma_set_layout_;
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (vkAllocateDescriptorSets(device_, &dai, &set) != VK_SUCCESS) return front;
    f.sets_used++;
    ToLayout(front->image, false, front->layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    VkDescriptorImageInfo imgs[2] = {{VK_NULL_HANDLE, front->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                     {VK_NULL_HANDLE, lut_.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    VkWriteDescriptorSet w[2]{};
    for (uint32_t i = 0; i < 2; i++) {
        w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        w[i].dstSet = set;
        w[i].dstBinding = i;
        w[i].descriptorCount = 1;
        w[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        w[i].pImageInfo = &imgs[i];
    }
    vkUpdateDescriptorSets(device_, 2, w, 0, nullptr);
    if (!BeginRendering(&gamma_t_, nullptr)) return front;
    VkCommandBuffer cb = Cmd();
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, gamma_pipe_);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, gamma_layout_, 0, 1, &set, 0, nullptr);
    VkViewport v{0, 0, float(gamma_t_.w), float(gamma_t_.h), 0.0f, 1.0f};
    VkRect2D r{{0, 0}, {gamma_t_.w, gamma_t_.h}};
    vkCmdSetViewport(cb, 0, 1, &v);
    vkCmdSetScissor(cb, 0, 1, &r);
    vkCmdDraw(cb, 3, 1, 0, 0);
    EndRendering();
    return &gamma_t_;
}

'''

EDITS = [
    ('    void SetGamma(const uint8_t*) override { LOG_FIRST(1, "vulkan: SetGamma is not done yet"); }\n',
     '    void SetGamma(const uint8_t* ramp) override;  // patch 0014: the ramp and brightness through GammaPass\n'),
    ('    VkPipelineLayout clear_layout_ = VK_NULL_HANDLE;  // MaskedClear\'s: the colour as a push constant\n',
     '    VkPipelineLayout clear_layout_ = VK_NULL_HANDLE;  // MaskedClear\'s: the colour as a push constant\n'
     '    // the gamma ramp and brightness (patch 0014): the front buffer through a 256-entry lookup before the screen\n'
     '    uint8_t ramp_[768] = {};\n'
     '    bool ramp_set_ = false, ramp_dirty_ = true, gamma_ = false;\n'
     '    float brightness_ = -1.0f;\n'
     '    Image lut_;\n'
     '    Target gamma_t_;\n'
     '    VkDescriptorSetLayout gamma_set_layout_ = VK_NULL_HANDLE;\n'
     '    VkPipelineLayout gamma_layout_ = VK_NULL_HANDLE;\n'
     '    VkPipeline gamma_pipe_ = VK_NULL_HANDLE;\n'
     '    Target* GammaPass(Target* front);\n'
     '    uint8_t Brighten(uint8_t v) const;\n'),
    ('        if (clear_layout_) vkDestroyPipelineLayout(device_, clear_layout_, nullptr);\n'
     '        clear_layout_ = VK_NULL_HANDLE;\n',
     '        if (clear_layout_) vkDestroyPipelineLayout(device_, clear_layout_, nullptr);\n'
     '        clear_layout_ = VK_NULL_HANDLE;\n'
     '        if (gamma_pipe_) vkDestroyPipeline(device_, gamma_pipe_, nullptr);\n'
     '        if (gamma_layout_) vkDestroyPipelineLayout(device_, gamma_layout_, nullptr);\n'
     '        if (gamma_set_layout_) vkDestroyDescriptorSetLayout(device_, gamma_set_layout_, nullptr);\n'
     '        gamma_pipe_ = VK_NULL_HANDLE;\n'
     '        gamma_layout_ = VK_NULL_HANDLE;\n'
     '        gamma_set_layout_ = VK_NULL_HANDLE;\n'
     '        DestroyImage(lut_);\n'
     '        {\n'
     '            Image g;\n'
     '            g.image = gamma_t_.image;\n'
     '            g.memory = gamma_t_.memory;\n'
     '            g.view = gamma_t_.view;\n'
     '            DestroyImage(g);\n'
     '            gamma_t_ = Target{};\n'
     '        }\n'),
    ('void VkBackend::MaskedClear(const State& s, Target& t, uint32_t count, const uint8_t* rects, uint32_t color,\n',
     SHADER.lstrip('\n') + 'void VkBackend::MaskedClear(const State& s, Target& t, uint32_t count, const uint8_t* rects, uint32_t color,\n'),
    ('void VkBackend::BlitToScreen(VkCommandBuffer cb, Target* front, uint32_t index) {\n',
     METHODS.lstrip('\n') + 'void VkBackend::BlitToScreen(VkCommandBuffer cb, Target* front, uint32_t index) {\n'),
    ('    BlitToScreen(cb, t, index);\n',
     '    t = GammaPass(t);  // patch 0014: the gamma ramp and brightness, when they are not the identity\n'
     '    BlitToScreen(cb, t, index);\n'),
]


def main():
    p = os.path.join(sys.argv[1], 'gpu', 'vk.cpp')
    t = open(p, encoding='utf-8', newline='').read()
    crlf = '\r\n' in t
    u = t.replace('\r\n', '\n')
    if 'GammaPass' in u:
        sys.exit('vk.cpp: already patched')
    for old, new in EDITS:
        n = u.count(old)
        if n != 1:
            sys.exit(f'vk.cpp: expected 1 match, found {n}: {old.splitlines()[0]!r}')
        u = u.replace(old, new)
    print(f'vk.cpp: {len(EDITS)} edits match')
    if '--check' in sys.argv:
        print('check only, nothing written')
        return
    open(p, 'w', encoding='utf-8', newline='').write(u.replace('\n', '\r\n') if crlf else u)
    print('written')


if __name__ == '__main__':
    main()
