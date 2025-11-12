#include "pipeline.h"

#include "graphics/devices/device.h"
#include "graphics/pipelines/shader.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/renderpass/renderpass.h"
#include "graphics/descriptors/descriptorset.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::Pipeline::Pipeline(Device *device, Swapchain *swapchain, DescriptorSet* descriptorSet,
                                       const std::string &fragShaderPath,
                                       const std::string &vertShaderPath) : m_vulkanDevice(device),
                                                                            m_targetSwapchain(
                                                                                    swapchain), m_uboDescriptorSet(descriptorSet) {
    m_fragShader = std::make_unique<Shader>(fragShaderPath, m_vulkanDevice);
    m_vertShader = std::make_unique<Shader>(vertShaderPath, m_vulkanDevice);


    createGraphicsPipeline(m_fragShader->GetShaderModule(), m_vertShader->GetShaderModule());
}


ZenithVK::Graphics::Pipeline::~Pipeline() {
    m_vertShader.reset();
    m_fragShader.reset();

    auto destroyPipelineLayout = Driver::GetDriver().GetProcAddr<PFN_vkDestroyPipelineLayout>(
            "vkDestroyPipelineLayout");

    destroyPipelineLayout(m_vulkanDevice->GetDevice(), m_vulkanPipelineLayout, nullptr);

    auto destroyPipeline = Driver::GetDriver().GetProcAddr<PFN_vkDestroyPipeline>(
            "vkDestroyPipeline");

    destroyPipeline(m_vulkanDevice->GetDevice(), m_vulkanPipeline, nullptr);
}

void debugShaderStage(const VkPipelineShaderStageCreateInfo& stage, const char* label) {
    __android_log_print(ANDROID_LOG_INFO, "VulkanDebug", "=== Shader Stage Debug: %s ===", label);
    __android_log_print(ANDROID_LOG_INFO, "VulkanDebug", "sType: %u (should be VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO = %u)",
                        stage.sType, VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
    __android_log_print(ANDROID_LOG_INFO, "VulkanDebug", "stage: %u (vertex=%u, fragment=%u)",
                        stage.stage, VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_FRAGMENT_BIT);
    __android_log_print(ANDROID_LOG_INFO, "VulkanDebug", "module ptr: %p", stage.module);
    __android_log_print(ANDROID_LOG_INFO, "VulkanDebug", "pName: %s", stage.pName ? stage.pName : "NULL");
    __android_log_print(ANDROID_LOG_INFO, "VulkanDebug", "pSpecializationInfo: %p", stage.pSpecializationInfo);
}


void ZenithVK::Graphics::Pipeline::createGraphicsPipeline(
        VkShaderModule vertexShaderModule,
        VkShaderModule fragmentShaderModule) {

    // --- Pipeline Layout ---
    VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
    pipelineLayoutInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    pipelineLayoutInfo.setLayoutCount = 1;
    pipelineLayoutInfo.pSetLayouts = &m_uboDescriptorSet->GetDescriptorSetLayout();
    pipelineLayoutInfo.pushConstantRangeCount = 0;
    pipelineLayoutInfo.pPushConstantRanges = nullptr;

    auto createPipelineLayout = Driver::GetDriver().GetProcAddr<PFN_vkCreatePipelineLayout>("vkCreatePipelineLayout");
    Graphics::Util::CHECK_VK_RESULT(
            createPipelineLayout(m_vulkanDevice->GetDevice(), &pipelineLayoutInfo, nullptr, &m_vulkanPipelineLayout),
            "pipeline layout", []() {}
    );

    // --- Shader Stages ---
    VkPipelineShaderStageCreateInfo vertStage{};
    vertStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    vertStage.stage = VK_SHADER_STAGE_VERTEX_BIT;
    vertStage.module = vertexShaderModule;
    vertStage.pName = "main";
    vertStage.pNext = nullptr;
    vertStage.flags = 0;
    vertStage.pSpecializationInfo = nullptr;

    VkPipelineShaderStageCreateInfo fragStage{};
    fragStage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    fragStage.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    fragStage.module = fragmentShaderModule;
    fragStage.pName = "main";
    fragStage.pNext = nullptr;
    fragStage.flags = 0;
    fragStage.pSpecializationInfo = nullptr;

    VkPipelineShaderStageCreateInfo shaderStages[] = { vertStage, fragStage };

    // --- Vertex Input ---
    auto attributeDescriptions = Vertex::getAttributeDescriptions();
    auto bindingDescriptions = Vertex::getBindingDescriptions();

    VkPipelineVertexInputStateCreateInfo vertexInputInfo{};
    vertexInputInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInputInfo.vertexBindingDescriptionCount = static_cast<uint32_t>(bindingDescriptions.size());
    vertexInputInfo.pVertexBindingDescriptions = bindingDescriptions.data();
    vertexInputInfo.vertexAttributeDescriptionCount = static_cast<uint32_t>(attributeDescriptions.size());
    vertexInputInfo.pVertexAttributeDescriptions = attributeDescriptions.data();

    // --- Input Assembly ---
    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    inputAssembly.primitiveRestartEnable = VK_FALSE;

    // --- Viewport & Scissor ---
    int width = m_targetSwapchain->GetSwapchainDetails().extent.width;
    int height = m_targetSwapchain->GetSwapchainDetails().extent.height;

    VkViewport viewport{};
    viewport.x = 0.0f;
    viewport.y = 0.0f;
    viewport.width = static_cast<float>(width);
    viewport.height = static_cast<float>(height);
    viewport.minDepth = 0.0f;
    viewport.maxDepth = 1.0f;

    VkRect2D scissor{};
    scissor.offset = {0, 0};
    scissor.extent = { static_cast<uint32_t>(width), static_cast<uint32_t>(height) };

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.pViewports = &viewport;
    viewportState.scissorCount = 1;
    viewportState.pScissors = &scissor;

    // --- Rasterization ---
    VkPipelineRasterizationStateCreateInfo rasterizer{};
    rasterizer.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterizer.depthClampEnable = VK_FALSE;
    rasterizer.rasterizerDiscardEnable = VK_FALSE;
    rasterizer.polygonMode = VK_POLYGON_MODE_FILL;
    rasterizer.lineWidth = 1.0f;
    rasterizer.cullMode = VK_CULL_MODE_NONE;
    rasterizer.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterizer.depthBiasEnable = VK_FALSE;

    // --- Multisample ---
    VkPipelineMultisampleStateCreateInfo multisampling{};
    multisampling.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisampling.sampleShadingEnable = VK_FALSE;
    multisampling.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    // --- Depth-Stencil ---
    VkPipelineDepthStencilStateCreateInfo depthStencil{};
    depthStencil.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthStencil.depthTestEnable = VK_TRUE;
    depthStencil.depthWriteEnable = VK_TRUE;
    depthStencil.depthCompareOp = VK_COMPARE_OP_LESS;
    depthStencil.depthBoundsTestEnable = VK_FALSE;
    depthStencil.stencilTestEnable = VK_FALSE;

    // --- Color Blend ---
    VkPipelineColorBlendAttachmentState colorBlendAttachment{};
    colorBlendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                          VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    colorBlendAttachment.blendEnable = VK_TRUE;

    VkPipelineColorBlendStateCreateInfo colorBlending{};
    colorBlending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    colorBlending.logicOpEnable = VK_FALSE;
    colorBlending.attachmentCount = 1;
    colorBlending.pAttachments = &colorBlendAttachment;

    // --- Pipeline Create Info ---
    VkGraphicsPipelineCreateInfo pipelineInfo{};
    pipelineInfo.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = shaderStages;
    pipelineInfo.pVertexInputState = &vertexInputInfo;
    pipelineInfo.pInputAssemblyState = &inputAssembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &rasterizer;
    pipelineInfo.pMultisampleState = &multisampling;
    pipelineInfo.pDepthStencilState = &depthStencil;
    pipelineInfo.pColorBlendState = &colorBlending;
    pipelineInfo.layout = m_vulkanPipelineLayout;
    pipelineInfo.renderPass = m_targetSwapchain->GetRenderPass();
    pipelineInfo.subpass = 0;
    pipelineInfo.basePipelineHandle = VK_NULL_HANDLE;
    pipelineInfo.basePipelineIndex = -1;

    debugShaderStage(shaderStages[0], "Vertex Shader");
    debugShaderStage(shaderStages[1], "Fragment Shader");

    auto createGraphicsPipelines = Driver::GetDriver().GetProcAddr<PFN_vkCreateGraphicsPipelines>("vkCreateGraphicsPipelines");
    Graphics::Util::CHECK_VK_RESULT(
            createGraphicsPipelines(m_vulkanDevice->GetDevice(), VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &m_vulkanPipeline),
            "graphics pipeline", [](){}
    );
}

void ZenithVK::Graphics::Pipeline::bind(VkCommandBuffer cmd) {
    auto cmdBindPipeline = Driver::GetDriver().GetProcAddr<PFN_vkCmdBindPipeline>(
            "vkCmdBindPipeline");

    cmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, m_vulkanPipeline);
}
