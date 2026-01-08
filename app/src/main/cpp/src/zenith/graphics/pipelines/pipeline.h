#pragma once

#include "core/engine.h"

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
        Pipeline(Device* device, Swapchain* swapchain, DescriptorSet* descriptorSet, const std::string& fragShaderPath, const std::string& vertShaderPath);
        ~Pipeline();

        VkPipelineLayout& GetPipelineLayout() {
            return m_vulkanPipelineLayout;
        }

        void createGraphicsPipeline(VkShaderModule fragmentShaderModule, VkShaderModule vertexShaderModule);

        void bind(VkCommandBuffer cmd);

    private:
        Device* m_vulkanDevice;
        Swapchain* m_targetSwapchain;

        VkPipeline m_vulkanPipeline;
        VkPipelineLayout m_vulkanPipelineLayout;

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

