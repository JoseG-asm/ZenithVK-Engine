#pragma once

#include "core/engine.h"

// forward declarations
namespace ZenithVK::Android {
    class Surface;
}

namespace ZenithVK::Graphics {
    class Device;
    class CommandBuffer;
    class Framebuffer;
    class Renderpass;
    class DepthBuffer;
    class Msaa;
}

namespace ZenithVK::Graphics {

    struct SwapchainInfo {
        VkSurfaceCapabilitiesKHR capabilities;

        std::vector<VkSurfaceFormatKHR> formats;
        std::vector<VkPresentModeKHR> present_modes;
    };

    struct SwapchainDetails {
        VkSurfaceFormatKHR format;
        VkPresentModeKHR present_mode;
        VkExtent2D extent;

        // number of swapchain images ->
        u32 imageCount;
    };

    class Swapchain {
    public:
        Swapchain(VkExtent2D* customExtent, Device *device, Android::Surface *surface, CommandBuffer* buffer);
        ~Swapchain();

        // getters
        SwapchainDetails &GetSwapchainDetails() {
            return m_swapchain_details;
        }

        VkRenderPass GetRenderPass() {
            return m_vulkanRenderPass;
        }

        // get frame buffer for the frame
        VkFramebuffer GetFrameBuffer(u32 imageIndex) {
            return m_swapChainFrameBuffers[imageIndex];
        }

        std::vector<VkImageView> &GetImageViews() {
            return m_swapChainImageViews;
        }

        template<typename T>
        T* GetAntialiasingMethod() {
            if(std::is_same_v<T, Msaa>) {
                return m_msaaAttachment.get();
            }
        }

        VkResult acquireNextImage(VkSemaphore& present, VkFence* lock,  u32 *imageIndex);

        VkResult queuePresent(VkSemaphore& wait, u32 *imageIndex);

        // helpers to image for now  left here
        void createImage(uint32_t width, uint32_t height, VkFormat format, VkSampleCountFlagBits samples, VkImageTiling tiling, VkImageUsageFlags usage, VkMemoryPropertyFlags properties, VkImage& image, VkDeviceMemory& imageMemory);

        void transitionImageLayout(VkImage image, VkFormat format, VkImageLayout oldLayout,
                                   VkImageLayout newLayout);

        void copyBufferToImage(VkBuffer buffer, VkImage image, uint32_t width, uint32_t height);

    private:
        void createSwapchain();
        void createImageViews();

        Device *m_vulkanDevice;
        Android::Surface *m_vulkanAndroidSurface;

        // swapchain components
        VkSwapchainKHR m_vulkanSwapChain;
        std::vector<VkImage> m_swapChainImages;
        std::vector<VkImageView> m_swapChainImageViews;

        // framebuffers per image
        std::unique_ptr<Framebuffer> m_frameBufferFactory;
        // handle from m_frameBufferFactory
        std::vector<VkFramebuffer> m_swapChainFrameBuffers;

        // render pass creation
        std::unique_ptr<Renderpass> m_targetRenderpassFactory;

        // handle from m_targetRenderpassFactory
        VkRenderPass m_vulkanRenderPass;

        // swapchain info for creation
        SwapchainInfo m_swapchain_info{};

        // params of swapchain after creation
        SwapchainDetails m_swapchain_details{};

        /* selected window extent */
        VkExtent2D* windowExtent;

        // command buffer for image transition layout
        CommandBuffer* m_vulkanCommandBuffers;

        // depth buffer
        std::unique_ptr<DepthBuffer> m_depthBuffer;

        // sampled color attach
        std::unique_ptr<Msaa> m_msaaAttachment;

        // functions
        PFN_vkQueueSubmit m_queueSubmit = nullptr;
        PFN_vkQueuePresentKHR m_queuePresentKHR = nullptr;
        PFN_vkAcquireNextImageKHR m_acquireNextImageKHR = nullptr;
        PFN_vkWaitForFences m_waitForFences = nullptr;
        PFN_vkGetPhysicalDeviceMemoryProperties m_getPhysicalDeviceMemoryProperties = nullptr;
        PFN_vkGetImageMemoryRequirements m_getImageMemoryRequirements = nullptr;
        PFN_vkCreateImage m_createImage = nullptr;
        PFN_vkAllocateMemory m_allocateMemory = nullptr;
        PFN_vkCmdPipelineBarrier m_cmdPipelineBarrier = nullptr;
        PFN_vkBindImageMemory m_bindImageMemory = nullptr;
        PFN_vkCmdCopyBufferToImage m_cmdCopyBufferToImage = nullptr;
        PFN_vkCreateSwapchainKHR m_createSwapchainKHR = nullptr;
        PFN_vkCreateImageView m_createImageView = nullptr;
        PFN_vkGetSwapchainImagesKHR m_getSwapchainImagesKHR = nullptr;
        PFN_vkDestroySwapchainKHR m_destroySwapchainKHR = nullptr;
        PFN_vkDestroyImageView m_destroyImageView = nullptr;
        PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR m_getPhysicalDeviceSurfaceCapabilitiesKHR = nullptr;
        PFN_vkGetPhysicalDeviceSurfaceFormatsKHR m_getPhysicalDeviceSurfaceFormatsKHR = nullptr;
        PFN_vkGetPhysicalDeviceSurfacePresentModesKHR m_getPhysicalDeviceSurfacePresentModesKHR = nullptr;
    };
}
