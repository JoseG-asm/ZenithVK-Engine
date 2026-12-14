#pragma once

#include "core/engine.h"
#include "graphics/renderer_config.h"

// forward declarations
namespace ZenithVK::Graphics {
    class Shader;
    class Device;
    class DescriptorSet;
    class Renderpass;
    class Swapchain;
}

namespace ZenithVK::Graphics {
    struct PipelineConfigInfo {
        VkViewport viewport;
        VkRect2D scissor;
        VkPipelineInputAssemblyStateCreateInfo inputAssemblyInfo;
        VkPipelineRasterizationStateCreateInfo rasterizationInfo;
        VkPipelineMultisampleStateCreateInfo multisampleInfo;
        VkPipelineColorBlendAttachmentState colorBlendAttachment;
        VkPipelineColorBlendStateCreateInfo colorBlendInfo;
        VkPipelineDepthStencilStateCreateInfo depthStencilInfo;
        VkPipelineDynamicStateCreateInfo dynamicStateInfo;
        VkPipelineLayout pipelineLayout{VK_NULL_HANDLE};
        VkRenderPass renderPass{VK_NULL_HANDLE};
        uint32_t subpass = 0;
    };

    class Pipeline {
    public:
        Pipeline(Device* device, Swapchain* swapchain, DescriptorSet* descriptorSet, const RendererConfig& config,
                 const std::string& fragShaderPath, const std::string& vertShaderPath);
        ~Pipeline();

        /// Sample shading effectively enabled on the graphics pipeline after capability negotiation.
        [[nodiscard]] u32 GetInstanceStride() const noexcept { return m_instanceStride; }

        [[nodiscard]] bool IsSampleShadingEnabled() const noexcept { return m_sampleShadingEnabled; }

        /// Topology fixed at pipeline creation; telemetry derives triangle counts from it.
        [[nodiscard]] VkPrimitiveTopology GetTopology() const noexcept { return m_topology; }

        VkPipelineLayout& GetPipelineLayout() {
            return m_vulkanPipelineLayout;
        }

        void bind(VkCommandBuffer cmd);

    private:
        void createGraphicsPipeline(VkShaderModule fragmentShaderModule, VkShaderModule vertexShaderModule);
        Device* m_vulkanDevice;
        Swapchain* m_targetSwapchain;

        // requested renderer preferences for the sample-shading negotiation
        RendererConfig::Requested m_config;
        bool m_sampleShadingEnabled = false;
        VkPrimitiveTopology m_topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        // Stride of instance binding 1, derived from minUniformBufferOffsetAlignment.
        u32 m_instanceStride = 64;

        VkPipeline m_vulkanPipeline = VK_NULL_HANDLE;
        VkPipelineLayout m_vulkanPipelineLayout = VK_NULL_HANDLE;

        // descriptors sets
        DescriptorSet* m_uboDescriptorSet;

        std::unique_ptr<Shader> m_fragShader;
        std::unique_ptr<Shader> m_vertShader;


        // functions
        PFN_vkDestroyPipelineLayout m_destroyPipelineLayout = nullptr;
        PFN_vkDestroyPipeline m_destroyPipeline = nullptr;
        PFN_vkCreatePipelineLayout m_createPipelineLayout = nullptr;
        PFN_vkCreateGraphicsPipelines m_createGraphicsPipelines = nullptr;
        PFN_vkCmdBindPipeline m_cmdBindPipeline = nullptr;
    };

}

