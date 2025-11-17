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
        u32 maxFramesInFlight;
    };

    class Swapchain {
    public:
        Swapchain(VkExtent2D* customExtent, Device *device, Android::Surface *surface, CommandBuffer* buffer);

        ~Swapchain();

        SwapchainDetails &GetSwapchainDetails() {
            return m_swapchain_details;
        }

        VkRenderPass GetRenderPass() {
            return m_vulkanRenderPass;
        }

        VkFramebuffer GetFrameBuffer(u32 imageIndex) {
            return m_swapChainFrameBuffers[imageIndex];
        }

        std::vector<VkImageView> &GetImageViews() {
            return m_swapChainImageViews;
        }

        VkResult acquireNextImage(u32 *imageIndex);

        VkResult submitCommandBuffer(const VkCommandBuffer *buffer, u32 *imageIndex);

        // helpers
        void createImage(uint32_t width, uint32_t height, VkFormat format, VkImageTiling tiling, VkImageUsageFlags usage, VkMemoryPropertyFlags properties, VkImage& image, VkDeviceMemory& imageMemory);

        void transitionImageLayout(VkImage image, VkFormat format, VkImageLayout oldLayout,
                                   VkImageLayout newLayout);

        void copyBufferToImage(VkBuffer buffer, VkImage image, uint32_t width, uint32_t height);

    private:
        void createSwapchain();

        void createImageViews();

        void createSyncObjects();

        Device *m_vulkanDevice;
        Android::Surface *m_vulkanAndroidSurface;

        // double buffering mode
        const u32 MAX_FRAMES_IN_FLIGHT = 2;

        std::vector<VkSemaphore> imageAvailableSemaphores;
        std::vector<VkSemaphore> renderFinishedSemaphores;
        std::vector<VkFence> inFlightFences;

        u32 currentFrame = 0;

        VkSwapchainKHR m_vulkanSwapChain;
        std::vector<VkImage> m_swapChainImages;
        std::vector<VkImageView> m_swapChainImageViews;

        std::unique_ptr<Framebuffer> m_frameBufferFactory;
        std::vector<VkFramebuffer> m_swapChainFrameBuffers;
        std::unique_ptr<Renderpass> m_targetRenderpass;
        VkRenderPass m_vulkanRenderPass;

        SwapchainInfo m_swapchain_info{};
        SwapchainDetails m_swapchain_details{};

        /* window extent */
        VkExtent2D* windowExtent;

        // command buffer for image transition layout
        CommandBuffer* m_vulkanCommandBuffers;

        // depth buffer
        std::unique_ptr<DepthBuffer> m_depthBuffer;

        // functions
        PFN_vkQueueSubmit m_queueSubmit = nullptr;
        PFN_vkQueuePresentKHR m_queuePresentKHR = nullptr;
        PFN_vkAcquireNextImageKHR m_acquireNextImageKHR = nullptr;
        PFN_vkWaitForFences m_waitForFences = nullptr;
        PFN_vkResetFences m_resetFences = nullptr;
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
        PFN_vkDestroySemaphore m_destroySemaphore = nullptr;
        PFN_vkCreateSemaphore m_createSemaphore = nullptr;
        PFN_vkCreateFence m_createFence = nullptr;
        PFN_vkDestroyFence m_destroyFence = nullptr;
        PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR m_getPhysicalDeviceSurfaceCapabilitiesKHR = nullptr;
        PFN_vkGetPhysicalDeviceSurfaceFormatsKHR m_getPhysicalDeviceSurfaceFormatsKHR = nullptr;
        PFN_vkGetPhysicalDeviceSurfacePresentModesKHR m_getPhysicalDeviceSurfacePresentModesKHR = nullptr;
    };
}
