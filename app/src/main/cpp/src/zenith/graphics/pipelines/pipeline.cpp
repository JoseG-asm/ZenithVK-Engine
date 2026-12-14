#include "pipeline.h"

#include <algorithm>
#include <array>
#include <vector>

#include "graphics/devices/device.h"
#include "graphics/pipelines/shader.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/renderpass/renderpass.h"
#include "graphics/antialiasing/msaa.h"
#include "graphics/descriptors/descriptorset.h"
#include "core/components/transform.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::Pipeline::Pipeline(Device *device, Swapchain *swapchain, DescriptorSet* descriptorSet,
                                       const RendererConfig& config, const std::string &fragShaderPath,
                                       const std::string &vertShaderPath) : m_vulkanDevice(device),
                                       m_targetSwapchain(swapchain), m_config(config.requested),
                                       m_uboDescriptorSet(descriptorSet) {
    m_destroyPipelineLayout = Driver::GetDriver().GetProcAddr<PFN_vkDestroyPipelineLayout>("vkDestroyPipelineLayout");
    m_destroyPipeline = Driver::GetDriver().GetProcAddr<PFN_vkDestroyPipeline>("vkDestroyPipeline");
    m_createPipelineLayout = Driver::GetDriver().GetProcAddr<PFN_vkCreatePipelineLayout>("vkCreatePipelineLayout");
    m_createGraphicsPipelines = Driver::GetDriver().GetProcAddr<PFN_vkCreateGraphicsPipelines>("vkCreateGraphicsPipelines");
    m_cmdBindPipeline = Driver::GetDriver().GetProcAddr<PFN_vkCmdBindPipeline>("vkCmdBindPipeline");

    m_fragShader = std::make_unique<Shader>(fragShaderPath, m_vulkanDevice);
    m_vertShader = std::make_unique<Shader>(vertShaderPath, m_vulkanDevice);

    createGraphicsPipeline(m_fragShader->GetShaderModule(), m_vertShader->GetShaderModule());
}


ZenithVK::Graphics::Pipeline::~Pipeline() {
    m_vertShader.reset();
    m_fragShader.reset();

    m_destroyPipeline(m_vulkanDevice->GetDevice(), m_vulkanPipeline, nullptr);
    m_destroyPipelineLayout(m_vulkanDevice->GetDevice(), m_vulkanPipelineLayout, nullptr);
}

void ZenithVK::Graphics::Pipeline::createGraphicsPipeline(VkShaderModule fragmentShaderModule,
                                                          VkShaderModule vertexShaderModule) {

    VkPipelineShaderStageCreateInfo shaderStages[2]{};

    // vert stage
    shaderStages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shaderStages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    shaderStages[0].module = vertexShaderModule;
    shaderStages[0].pName = "main";
    shaderStages[0].flags = 0;
    shaderStages[0].pNext = nullptr;
    shaderStages[0].pSpecializationInfo = nullptr;

    // frag shader
    shaderStages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    shaderStages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    shaderStages[1].module = fragmentShaderModule;
    shaderStages[1].pName = "main";
    shaderStages[1].flags = 0;
    shaderStages[1].pNext = nullptr;
    shaderStages[1].pSpecializationInfo = nullptr;


    // texture and global
    // set 0, 1, 2 (Camera, Texture, Transform)
    std::vector<VkDescriptorSetLayout> layouts{ m_uboDescriptorSet->GetCameraDescriptorSetLayout(), m_uboDescriptorSet->GetTextureDescriptorSetLayout(), m_uboDescriptorSet->GetTransformDescriptorSetLayout()};
    VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
    pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayoutInfo.setLayoutCount = layouts.size();
    pipelineLayoutInfo.pSetLayouts = layouts.data();
    pipelineLayoutInfo.pushConstantRangeCount = 0;
    pipelineLayoutInfo.pPushConstantRanges = nullptr;

    auto bindingDescriptions = Vertex::getBindingDescriptions();
    // Keep the returned array in a named variable: taking begin() and end() from two separate
    // temporaries builds an invalid range and corrupts the vertex input state.
    const auto meshAttributes = Vertex::getAttributeDescriptions();
    std::vector<VkVertexInputAttributeDescription> attributeDescriptions(meshAttributes.begin(),
                                                                        meshAttributes.end());
    // Instance binding: the model matrix of each instance is read from the image's transform arena.
    // The same pipeline also serves the traditional path, which binds that buffer with one instance and
    // keeps the dynamic uniform block; the vertex shader decides which source to use.
    const VkDeviceSize instanceStride = std::max<VkDeviceSize>(
            64, m_vulkanDevice->GetProperties().limits.minUniformBufferOffsetAlignment);
    m_instanceStride = static_cast<u32>(instanceStride);
    bindingDescriptions.push_back({1, static_cast<u32>(instanceStride), VK_VERTEX_INPUT_RATE_INSTANCE});
    const std::array<VkVertexInputAttributeDescription, 4> instanceAttributes{{
            {3, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
            {4, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16},
            {5, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32},
            {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 48}}};
    attributeDescriptions.insert(attributeDescriptions.end(), instanceAttributes.begin(),
                                 instanceAttributes.end());

    VkPipelineVertexInputStateCreateInfo vertexInputInfo{};
    vertexInputInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInputInfo.vertexAttributeDescriptionCount = (u32)attributeDescriptions.size();
    vertexInputInfo.vertexBindingDescriptionCount = (u32)bindingDescriptions.size();
    vertexInputInfo.pVertexAttributeDescriptions = attributeDescriptions.data();
    vertexInputInfo.pVertexBindingDescriptions = bindingDescriptions.data();

    PipelineConfigInfo configInfo{};

    /* input assembly state */
    configInfo.inputAssemblyInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    // Every mesh is submitted as an explicit triangle list: the stress cube emits 36 indices, the churn
    // quads six vertices when non-indexed, and the demo quad six indices. A triangle strip reinterprets
    // any index sequence as a continuous strip, so the cube's faces were connected by fold-over
    // triangles with discontinuous UVs. The list topology is the only one the mesh formats ask for.
    configInfo.inputAssemblyInfo.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    m_topology = configInfo.inputAssemblyInfo.topology;
    configInfo.inputAssemblyInfo.primitiveRestartEnable = VK_FALSE;

    int width, height;
    width = m_targetSwapchain->GetSwapchainDetails().extent.width;
    height = m_targetSwapchain->GetSwapchainDetails().extent.height;

    // viewport and scissor configuration
    configInfo.viewport.x = 0.0f;
    configInfo.viewport.y = 0.0f;
    configInfo.viewport.width = static_cast<float>(width);
    configInfo.viewport.height = static_cast<float>(height);
    configInfo.viewport.minDepth = 0.0f;
    configInfo.viewport.maxDepth = 1.0f;

    configInfo.scissor.offset = {0, 0};
    configInfo.scissor.extent = {(u32) width, (u32) height};

    /* rasterization state */
    configInfo.rasterizationInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    configInfo.rasterizationInfo.depthClampEnable = VK_FALSE;
    configInfo.rasterizationInfo.rasterizerDiscardEnable = VK_FALSE;
    configInfo.rasterizationInfo.polygonMode = VK_POLYGON_MODE_FILL;
    configInfo.rasterizationInfo.lineWidth = 1.0f;
    configInfo.rasterizationInfo.cullMode = VK_CULL_MODE_NONE;
    configInfo.rasterizationInfo.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    configInfo.rasterizationInfo.depthBiasEnable = VK_FALSE;
    configInfo.rasterizationInfo.depthBiasConstantFactor = 0.0f; // Optional
    configInfo.rasterizationInfo.depthBiasClamp = 0.0f; // Optional
    configInfo.rasterizationInfo.depthBiasSlopeFactor = 0.0f; // Optional

    /* multisampling state msaa */
    configInfo.multisampleInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    configInfo.multisampleInfo.rasterizationSamples = m_targetSwapchain->GetAntialiasingMethod<Msaa>()->GetSamplesCount();
    m_sampleShadingEnabled = RendererConfig::negotiateSampleShading(m_config,
            m_vulkanDevice->GetEnabledFeatures().sampleRateShading,
            configInfo.multisampleInfo.rasterizationSamples);
    configInfo.multisampleInfo.sampleShadingEnable = m_sampleShadingEnabled;
    configInfo.multisampleInfo.minSampleShading = 1.0f; // Optional
    configInfo.multisampleInfo.pSampleMask = nullptr; // Optional
    configInfo.multisampleInfo.alphaToCoverageEnable = VK_FALSE; // Optional
    configInfo.multisampleInfo.alphaToOneEnable = VK_FALSE; // Optional

    configInfo.colorBlendAttachment.colorWriteMask =
            VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT |
            VK_COLOR_COMPONENT_A_BIT;
    configInfo.colorBlendAttachment.blendEnable = VK_FALSE;
    configInfo.colorBlendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_ONE; // Optional
    configInfo.colorBlendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ZERO; // Optional
    configInfo.colorBlendAttachment.colorBlendOp = VK_BLEND_OP_ADD; // Optional
    configInfo.colorBlendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE; // Optional
    configInfo.colorBlendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ZERO; // Optional
    configInfo.colorBlendAttachment.alphaBlendOp = VK_BLEND_OP_ADD; // Optional

    configInfo.colorBlendInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    configInfo.colorBlendInfo.logicOpEnable = VK_FALSE;
    configInfo.colorBlendInfo.logicOp = VK_LOGIC_OP_COPY; // Optional
    configInfo.colorBlendInfo.attachmentCount = 1;
    configInfo.colorBlendInfo.pAttachments = &configInfo.colorBlendAttachment;
    configInfo.colorBlendInfo.blendConstants[0] = 0.0f; // Optional
    configInfo.colorBlendInfo.blendConstants[1] = 0.0f; // Optional
    configInfo.colorBlendInfo.blendConstants[2] = 0.0f; // Optional
    configInfo.colorBlendInfo.blendConstants[3] = 0.0f; // Optional

    configInfo.depthStencilInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    configInfo.depthStencilInfo.depthTestEnable = VK_TRUE;
    configInfo.depthStencilInfo.depthWriteEnable = VK_TRUE;
    configInfo.depthStencilInfo.depthCompareOp = VK_COMPARE_OP_LESS;
    configInfo.depthStencilInfo.depthBoundsTestEnable = VK_FALSE;
    configInfo.depthStencilInfo.minDepthBounds = 0.0f; // Optional
    configInfo.depthStencilInfo.maxDepthBounds = 1.0f; // Optional
    configInfo.depthStencilInfo.stencilTestEnable = VK_FALSE;
    configInfo.depthStencilInfo.front = {}; // Optional
    configInfo.depthStencilInfo.back = {}; // Optional

    // attach renderpass target for pipeline
    configInfo.renderPass = m_targetSwapchain->GetRenderPass();

    VkPipelineViewportStateCreateInfo viewportInfo{};
    viewportInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportInfo.viewportCount = 1;
    viewportInfo.pViewports = &configInfo.viewport;
    viewportInfo.scissorCount = 1;
    viewportInfo.pScissors = &configInfo.scissor;

    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = shaderStages;
    pipelineInfo.pVertexInputState = &vertexInputInfo;
    pipelineInfo.pInputAssemblyState = &configInfo.inputAssemblyInfo;
    pipelineInfo.pViewportState = &viewportInfo;
    pipelineInfo.pRasterizationState = &configInfo.rasterizationInfo;
    pipelineInfo.pMultisampleState = &configInfo.multisampleInfo;
    pipelineInfo.pColorBlendState = &configInfo.colorBlendInfo;
    pipelineInfo.pDepthStencilState = &configInfo.depthStencilInfo;
    pipelineInfo.pDynamicState = nullptr;

    pipelineInfo.renderPass = configInfo.renderPass;
    pipelineInfo.subpass = configInfo.subpass;

    pipelineInfo.basePipelineIndex = -1;
    pipelineInfo.basePipelineHandle = VK_NULL_HANDLE;

    const VkDevice device = m_vulkanDevice->GetDevice();
    Util::CHECK_VK_RESULT(m_createPipelineLayout(device, &pipelineLayoutInfo, nullptr, &m_vulkanPipelineLayout),
                          "vkCreatePipelineLayout");
    pipelineInfo.layout = m_vulkanPipelineLayout;
    const VkResult result = m_createGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &m_vulkanPipeline);
    if (result != VK_SUCCESS) {
        m_destroyPipeline(device, m_vulkanPipeline, nullptr);
        m_destroyPipelineLayout(device, m_vulkanPipelineLayout, nullptr);
        Util::CHECK_VK_RESULT(result, "vkCreateGraphicsPipelines");
    }
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "GPU=%s samples=%u sampleShading=%u requestedSampleShading=%u anisotropy=%u",
                        m_vulkanDevice->GetProperties().deviceName,
                        static_cast<u32>(configInfo.multisampleInfo.rasterizationSamples),
                        m_sampleShadingEnabled ? 1u : 0u, m_config.sampleShading ? 1u : 0u,
                        m_vulkanDevice->GetEnabledFeatures().samplerAnisotropy);
}

void ZenithVK::Graphics::Pipeline::bind(VkCommandBuffer cmd) {
    m_cmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_vulkanPipeline);
}
