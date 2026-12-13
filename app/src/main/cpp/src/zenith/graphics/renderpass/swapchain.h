#pragma once

#include "core/engine.h"
#include "graphics/renderer_config.h"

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
    class Uploader;
}

namespace ZenithVK::Graphics {

    struct SwapchainDetails {
        VkSurfaceFormatKHR format;
        VkPresentModeKHR present_mode;
        VkExtent2D extent;
        VkExtent2D displayExtent;
        /// Native window extent the swapchain was created for, before any pre-transform swap. This is the
        /// coordinate space the recreation gate compares against.
        VkExtent2D windowExtent{};
        VkSurfaceTransformFlagBitsKHR preTransform;
        VkCompositeAlphaFlagBitsKHR compositeAlpha;
        u32 requestedImageCount;
        glm::mat4 clipTransform{1.0f};

        // number of swapchain images ->
        u32 imageCount;
    };

    class Swapchain {
    public:
        Swapchain(VkExtent2D windowExtent, Device* device, Android::Surface* surface, CommandBuffer* buffer,
                  const RendererConfig& config, VkSwapchainKHR oldSwapchain = VK_NULL_HANDLE);
        ~Swapchain();
        Swapchain(const Swapchain&) = delete;
        Swapchain& operator=(const Swapchain&) = delete;
        Swapchain(Swapchain&&) = delete;
        Swapchain& operator=(Swapchain&&) = delete;

        // getters
        const SwapchainDetails& GetSwapchainDetails() const {
            return m_swapchain_details;
        }

        VkRenderPass GetRenderPass() {
            return m_vulkanRenderPass;
        }

        // get frame buffer for the frame
        VkFramebuffer GetFrameBuffer(u32 imageIndex) const;
        VkSwapchainKHR GetHandle() const { return m_vulkanSwapChain; }
        bool needsRecreation(VkExtent2D windowExtent) const;

        std::vector<VkImageView> &GetImageViews() {
            return m_swapChainImageViews;
        }

        template<typename T>
        T* GetAntialiasingMethod() {
            if(std::is_same_v<T, Msaa>) {
                return m_msaaAttachment.get();
            }
        }

        [[nodiscard]] VkResult acquireNextImage(VkSemaphore imageAvailable, u64 timeoutNs, u32& imageIndex);

        [[nodiscard]] VkResult queuePresent(VkSemaphore renderFinished, u32 imageIndex, VkFence retirementFence,
                                            u64* presentId = nullptr);

        /// True when `vkWaitForPresentKHR` is usable, which also means present ids are chained.
        [[nodiscard]] bool HasPresentWait() const noexcept {
            return m_waitForPresentKHR != nullptr;
        }

        /// Blocks until the presentation engine reports the given id as presented, or the timeout expires.
        [[nodiscard]] VkResult waitForPresent(u64 presentId, u64 timeoutNs) const;

        // helpers to image for now  left here
        void createImage(uint32_t width, uint32_t height, VkFormat format, VkSampleCountFlagBits samples, VkImageTiling tiling, VkImageUsageFlags usage, VkMemoryPropertyFlags properties, VkImage& image, VkDeviceMemory& imageMemory);

        VkImageView createImageView(VkImage image, VkFormat format, VkImageAspectFlags aspect);
        VkImageView createAttachment(VkFormat format, VkSampleCountFlagBits samples, VkImageUsageFlags usage,
                                     VkImageAspectFlags aspect, VkImage& image, VkDeviceMemory& memory);

        /// Batched staging for textures and vertex buffers. Callers stage resources and flush before use.
        Uploader& GetUploader() {
            return *m_uploader;
        }

    private:
        SwapchainDetails selectDetails(VkExtent2D windowExtent) const;
        void createSwapchain(VkExtent2D windowExtent, VkSwapchainKHR oldSwapchain);
        void releaseResources() noexcept;

        Device *m_vulkanDevice;
        Android::Surface *m_vulkanAndroidSurface;

        // requested renderer preferences, kept by value so recreation negotiates the same policy
        RendererConfig m_config;

        // swapchain components
        VkSwapchainKHR m_vulkanSwapChain = VK_NULL_HANDLE;
        std::vector<VkImage> m_swapChainImages;
        std::vector<VkImageView> m_swapChainImageViews;

        // framebuffers per image
        std::unique_ptr<Framebuffer> m_frameBufferFactory;

        // render pass creation
        std::unique_ptr<Renderpass> m_targetRenderpassFactory;

        // handle from m_targetRenderpassFactory
        VkRenderPass m_vulkanRenderPass = VK_NULL_HANDLE;

        // params of swapchain after creation
        SwapchainDetails m_swapchain_details{};

        // command buffer for image transition layout
        CommandBuffer* m_vulkanCommandBuffers;

        // batched staging arena shared by every texture and mesh upload of this swapchain generation
        std::unique_ptr<Uploader> m_uploader;

        // depth buffer
        std::unique_ptr<DepthBuffer> m_depthBuffer;

        // sampled color attach
        std::unique_ptr<Msaa> m_msaaAttachment;

        // monotonic present id used by optional pacing and presentation measurements
        u64 m_presentId = 0;

        // functions
        PFN_vkWaitForPresentKHR m_waitForPresentKHR = nullptr;
        PFN_vkQueuePresentKHR m_queuePresentKHR = nullptr;
        PFN_vkAcquireNextImageKHR m_acquireNextImageKHR = nullptr;
        PFN_vkGetPhysicalDeviceMemoryProperties m_getPhysicalDeviceMemoryProperties = nullptr;
        PFN_vkGetImageMemoryRequirements m_getImageMemoryRequirements = nullptr;
        PFN_vkCreateImage m_createImage = nullptr;
        PFN_vkDestroyImage m_destroyImage = nullptr;
        PFN_vkFreeMemory m_freeMemory = nullptr;
        PFN_vkAllocateMemory m_allocateMemory = nullptr;
        PFN_vkBindImageMemory m_bindImageMemory = nullptr;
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
