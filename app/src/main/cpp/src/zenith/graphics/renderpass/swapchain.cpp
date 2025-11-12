#include "swapchain.h"

#include "android/surface_android.h"
#include "graphics/devices/device.h"
#include "graphics/renderpass/renderpass.h"
#include "graphics/commandbuffers/commandbuffer.h"
#include "graphics/buffers/depthbuffer.h"
#include "graphics/renderpass/framebuffer.h"
#include "graphics/driver.h"
#include "graphics/util.h"

// functions
PFN_vkQueueSubmit g_queueSubmit = nullptr;
PFN_vkQueuePresentKHR g_queuePresentKHR = nullptr;
PFN_vkAcquireNextImageKHR g_acquireNextImageKHR = nullptr;
PFN_vkWaitForFences g_waitForFences = nullptr;
PFN_vkResetFences g_resetFences = nullptr;


PFN_vkGetPhysicalDeviceMemoryProperties g_getPhysicalDeviceMemoryProperties = nullptr;
PFN_vkGetImageMemoryRequirements g_getImageMemoryRequirements = nullptr;
PFN_vkCreateImage g_createImage = nullptr;
PFN_vkAllocateMemory g_allocateMemory = nullptr;
PFN_vkFreeMemory g_freeMemory = nullptr;
PFN_vkCmdPipelineBarrier g_cmdPipelineBarrier = nullptr;
PFN_vkBindImageMemory g_bindImageMemory = nullptr;
PFN_vkCmdCopyBufferToImage g_cmdCopyBufferToImage = nullptr;

ZenithVK::Graphics::Swapchain::Swapchain(VkExtent2D* customExtent, Device *device, Android::Surface *surface, CommandBuffer* buffer)
        : m_vulkanDevice(device), m_vulkanAndroidSurface(surface), m_vulkanCommandBuffers(buffer), windowExtent(customExtent) {
    g_queueSubmit = Driver::GetDriver().GetProcAddr<PFN_vkQueueSubmit>("vkQueueSubmit");
    g_queuePresentKHR = Driver::GetDriver().GetProcAddr<PFN_vkQueuePresentKHR>("vkQueuePresentKHR");
    g_acquireNextImageKHR = Driver::GetDriver().GetProcAddr<PFN_vkAcquireNextImageKHR>("vkAcquireNextImageKHR");
    g_waitForFences = Driver::GetDriver().GetProcAddr<PFN_vkWaitForFences>("vkWaitForFences");
    g_resetFences = Driver::GetDriver().GetProcAddr<PFN_vkResetFences>("vkResetFences");
    g_getPhysicalDeviceMemoryProperties = Driver::GetDriver().GetProcAddr<PFN_vkGetPhysicalDeviceMemoryProperties>(
            "vkGetPhysicalDeviceMemoryProperties");
    g_allocateMemory = Driver::GetDriver().GetProcAddr<PFN_vkAllocateMemory>("vkAllocateMemory");
    g_freeMemory = Driver::GetDriver().GetProcAddr<PFN_vkFreeMemory>("vkFreeMemory");
    g_createImage = Driver::GetDriver().GetProcAddr<PFN_vkCreateImage>("vkCreateImage");
    g_getImageMemoryRequirements = Driver::GetDriver().GetProcAddr<PFN_vkGetImageMemoryRequirements>(
            "vkGetImageMemoryRequirements");

    g_bindImageMemory = Driver::GetDriver().GetProcAddr<PFN_vkBindImageMemory>("vkBindImageMemory");

    g_cmdPipelineBarrier = Driver::GetDriver().GetProcAddr<PFN_vkCmdPipelineBarrier>("vkCmdPipelineBarrier");
    g_cmdCopyBufferToImage = Driver::GetDriver().GetProcAddr<PFN_vkCmdCopyBufferToImage>("vkCmdCopyBufferToImage");

    createSwapchain();
    createImageViews();
    createSyncObjects();

    // depth buffer
    m_depthBuffer = std::make_unique<DepthBuffer>(m_vulkanDevice, this);

    // hook pass
    m_targetRenderpass = std::make_unique<Graphics::Renderpass>(device, this, m_depthBuffer.get());

    // define swapchain pass for our framebuffers
    m_vulkanRenderPass = m_targetRenderpass->GetRenderpass();

    m_frameBufferFactory = std::make_unique<Framebuffer>(this, device, m_depthBuffer.get());
    m_swapChainFrameBuffers = m_frameBufferFactory->GetFramebuffers();
}

ZenithVK::Graphics::Swapchain::~Swapchain() {

    auto destroySwapchainKHR = Driver::GetDriver().GetProcAddr<PFN_vkDestroySwapchainKHR>(
            "vkDestroySwapchainKHR");
    auto destroyImageView = Driver::GetDriver().GetProcAddr<PFN_vkDestroyImageView>(
            "vkDestroyImageView");
    auto destroySemaphore = Driver::GetDriver().GetProcAddr<PFN_vkDestroySemaphore>(
            "vkDestroySemaphore");
    auto destroyFence = Driver::GetDriver().GetProcAddr<PFN_vkDestroyFence>("vkDestroyFence");

    m_depthBuffer.reset();
    m_targetRenderpass.reset();
    m_frameBufferFactory.reset();

    for (auto &imageView: m_swapChainImageViews) {
        destroyImageView(m_vulkanDevice->GetDevice(), imageView, nullptr);
    }

    for (u32 i = 0; i < MAX_FRAMES_IN_FLIGHT; ++i) {
        destroySemaphore(m_vulkanDevice->GetDevice(), renderFinishedSemaphores[i], nullptr);
        destroySemaphore(m_vulkanDevice->GetDevice(),  imageAvailableSemaphores[i], nullptr);
        destroyFence(m_vulkanDevice->GetDevice(),  inFlightFences[i], nullptr);

    }

    destroySwapchainKHR(m_vulkanDevice->GetDevice(), m_vulkanSwapChain, nullptr);
}

void ZenithVK::Graphics::Swapchain::createSwapchain() {
    const auto querySwapchainSupport = [this](SwapchainInfo &info) {
        auto getCapabilities = Driver::GetDriver().GetProcAddr<PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR>(
                "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");
        auto getFormats = Driver::GetDriver().GetProcAddr<PFN_vkGetPhysicalDeviceSurfaceFormatsKHR>(
                "vkGetPhysicalDeviceSurfaceFormatsKHR");
        auto getPresentModes = Driver::GetDriver().GetProcAddr<PFN_vkGetPhysicalDeviceSurfacePresentModesKHR>(
                "vkGetPhysicalDeviceSurfacePresentModesKHR");

        getCapabilities(m_vulkanDevice->GetPhysicalDevice(), m_vulkanAndroidSurface->GetSurface(),
                        &info.capabilities);

        uint32_t formatCount = 0;
        getFormats(m_vulkanDevice->GetPhysicalDevice(), m_vulkanAndroidSurface->GetSurface(),
                   &formatCount, nullptr);
        if (formatCount != 0) {
            info.formats.resize(formatCount);
            getFormats(m_vulkanDevice->GetPhysicalDevice(), m_vulkanAndroidSurface->GetSurface(),
                       &formatCount, info.formats.data());
        }

        uint32_t presentModeCount = 0;
        getPresentModes(m_vulkanDevice->GetPhysicalDevice(), m_vulkanAndroidSurface->GetSurface(),
                        &presentModeCount, nullptr);
        if (presentModeCount != 0) {
            info.present_modes.resize(presentModeCount);
            getPresentModes(m_vulkanDevice->GetPhysicalDevice(),
                            m_vulkanAndroidSurface->GetSurface(), &presentModeCount,
                            info.present_modes.data());
        }
    };

    querySwapchainSupport(m_swapchain_info);

    // choose surface format (fallback to first if not found)
    auto selectedFormatIt = std::find_if(m_swapchain_info.formats.begin(),
                                         m_swapchain_info.formats.end(),
                                         [](const VkSurfaceFormatKHR &fmt) {
                                             return (fmt.format == VK_FORMAT_B8G8R8A8_SRGB &&
                                                     fmt.colorSpace ==
                                                     VK_COLOR_SPACE_SRGB_NONLINEAR_KHR);
                                         });
    VkSurfaceFormatKHR chosenFormat = (selectedFormatIt != m_swapchain_info.formats.end()) ? *selectedFormatIt : m_swapchain_info.formats[0];

    VkPresentModeKHR chosenPresent = VK_PRESENT_MODE_FIFO_KHR; // fallback fifo always
    if (!m_swapchain_info.present_modes.empty()) {
        auto pmIt = std::find(m_swapchain_info.present_modes.begin(),
                              m_swapchain_info.present_modes.end(),
                              VK_PRESENT_MODE_MAILBOX_KHR);

        if (pmIt != m_swapchain_info.present_modes.end()) {
            chosenPresent = VK_PRESENT_MODE_MAILBOX_KHR;
        }
    }

    // choose extent
    auto surfaceWindowExtent = m_swapchain_info.capabilities.currentExtent;
    auto chooseExtent2D = [&]() {
        if (m_swapchain_info.capabilities.currentExtent.width !=
            std::numeric_limits<uint32_t>::max()) {
            return m_swapchain_info.capabilities.currentExtent;
        } else {
            VkExtent2D actualExtent = surfaceWindowExtent;
            actualExtent.width = std::max(m_swapchain_info.capabilities.minImageExtent.width,
                                          std::min(
                                                  m_swapchain_info.capabilities.maxImageExtent.width,
                                                  actualExtent.width));
            actualExtent.height = std::max(m_swapchain_info.capabilities.minImageExtent.height,
                                           std::min(
                                                   m_swapchain_info.capabilities.maxImageExtent.height,
                                                   actualExtent.height));
            return actualExtent;
        }
    };

    VkExtent2D chosenExtent = chooseExtent2D();

    uint32_t imageCount = m_swapchain_info.capabilities.minImageCount + 1;
    if (m_swapchain_info.capabilities.maxImageCount > 0 &&
        imageCount > m_swapchain_info.capabilities.maxImageCount) {
        imageCount = m_swapchain_info.capabilities.maxImageCount;
    }

    VkSwapchainCreateInfoKHR createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    createInfo.surface = m_vulkanAndroidSurface->GetSurface();
    createInfo.minImageCount = imageCount;
    createInfo.imageFormat = chosenFormat.format;
    createInfo.imageColorSpace = chosenFormat.colorSpace;

    if(windowExtent == nullptr) {
        createInfo.imageExtent = chosenExtent;
    } else {
        createInfo.imageExtent = *windowExtent;
    }

    createInfo.imageArrayLayers = 1;
    createInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

    std::vector<uint32_t> queueFamilyIndices = {
            std::get<0>(m_vulkanDevice->GetQueueIndex()),
            std::get<1>(m_vulkanDevice->GetQueueIndex())
    };

    if (queueFamilyIndices[0] != queueFamilyIndices[1]) {
        createInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        createInfo.queueFamilyIndexCount = static_cast<uint32_t>(queueFamilyIndices.size());
        createInfo.pQueueFamilyIndices = queueFamilyIndices.data();
    } else {
        createInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        createInfo.queueFamilyIndexCount = 0;
        createInfo.pQueueFamilyIndices = nullptr;
    }

    createInfo.preTransform = m_swapchain_info.capabilities.currentTransform;

    VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    VkCompositeAlphaFlagBitsKHR compositeCandidates[] = {
            VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
            VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
            VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
            VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR
    };

    for (auto candidate: compositeCandidates) {
        if (m_swapchain_info.capabilities.supportedCompositeAlpha & candidate) {
            compositeAlpha = candidate;
            break;
        }
    }

    createInfo.compositeAlpha = compositeAlpha;

    createInfo.presentMode = chosenPresent;
    createInfo.clipped = VK_TRUE;
    createInfo.oldSwapchain = VK_NULL_HANDLE;

    auto createSwapchainKHR = Driver::GetDriver().GetProcAddr<PFN_vkCreateSwapchainKHR>(
            "vkCreateSwapchainKHR");
    auto getSwapchainImagesKHR = Driver::GetDriver().GetProcAddr<PFN_vkGetSwapchainImagesKHR>(
            "vkGetSwapchainImagesKHR");

    Util::CHECK_VK_RESULT(createSwapchainKHR(m_vulkanDevice->GetDevice(), &createInfo, nullptr,
                                             &m_vulkanSwapChain),
                          "swapchain", []() {});


    uint32_t actualImageCount = 0;
    VkResult r = getSwapchainImagesKHR(m_vulkanDevice->GetDevice(), m_vulkanSwapChain,
                                       &actualImageCount, nullptr);

    m_swapChainImages.resize(actualImageCount);
    r = getSwapchainImagesKHR(m_vulkanDevice->GetDevice(), m_vulkanSwapChain, &actualImageCount,
                              m_swapChainImages.data());

    // fill details of swapchain crated
    m_swapchain_details.imageCount = actualImageCount;
    m_swapchain_details.extent = chosenExtent;
    m_swapchain_details.format = chosenFormat;
    m_swapchain_details.present_mode = chosenPresent;
    m_swapchain_details.maxFramesInFlight = MAX_FRAMES_IN_FLIGHT;
}


void ZenithVK::Graphics::Swapchain::createImageViews() {
    m_swapChainImageViews.resize(m_swapChainImages.size());

    auto createImageView = Driver::GetDriver().GetProcAddr<PFN_vkCreateImageView>(
            "vkCreateImageView");

    for (size_t i = 0; i < m_swapChainImages.size(); i++) {
        VkImageViewCreateInfo viewInfo{};
        viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        viewInfo.image = m_swapChainImages[i];
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = m_swapchain_details.format.format;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;

        Util::CHECK_VK_RESULT(createImageView(m_vulkanDevice->GetDevice(), &viewInfo, nullptr,
                                              &m_swapChainImageViews[i]), "image view", []() {

        });
    }

}

void ZenithVK::Graphics::Swapchain::createSyncObjects() {
    auto createSemaphore = Driver::GetDriver().GetProcAddr<PFN_vkCreateSemaphore>(
            "vkCreateSemaphore");
    auto createFence = Driver::GetDriver().GetProcAddr<PFN_vkCreateFence>("vkCreateFence");

    renderFinishedSemaphores.resize(MAX_FRAMES_IN_FLIGHT);
    imageAvailableSemaphores.resize(MAX_FRAMES_IN_FLIGHT);
    inFlightFences.resize(MAX_FRAMES_IN_FLIGHT);

    VkSemaphoreCreateInfo semaphoreInfo = {};
    semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fenceInfo = {};
    fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    for (u32 i = 0; i < MAX_FRAMES_IN_FLIGHT; i++) {
        if (createSemaphore(m_vulkanDevice->GetDevice(), &semaphoreInfo, nullptr, &imageAvailableSemaphores[i]) != VK_SUCCESS ||
            createSemaphore(m_vulkanDevice->GetDevice(), &semaphoreInfo, nullptr, &renderFinishedSemaphores[i]) != VK_SUCCESS ||
            createFence(m_vulkanDevice->GetDevice(), &fenceInfo, nullptr, &inFlightFences[i]) != VK_SUCCESS) {
            throw std::runtime_error("failed to create synchronization objects for a frame!");
        }
    }
}

VkResult ZenithVK::Graphics::Swapchain::acquireNextImage(uint32_t *imageIndex) {

    g_waitForFences(m_vulkanDevice->GetDevice(), 1, &inFlightFences[currentFrame], VK_TRUE, UINT64_MAX);
    g_resetFences(m_vulkanDevice->GetDevice(), 1, &inFlightFences[currentFrame]);

    VkResult result = g_acquireNextImageKHR(
            m_vulkanDevice->GetDevice(),
            m_vulkanSwapChain,
            UINT64_MAX,
            imageAvailableSemaphores[currentFrame],
            VK_NULL_HANDLE,
            imageIndex
    );

    return result;
}

VkResult ZenithVK::Graphics::Swapchain::submitCommandBuffer(
        const VkCommandBuffer *buffer, uint32_t *imageIndex) {

    VkResult ret{VK_ERROR_INITIALIZATION_FAILED};
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;

    VkSemaphore waitSemaphores[] = { imageAvailableSemaphores[currentFrame] };
    VkPipelineStageFlags waitStages[] = { VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT };
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = waitSemaphores;
    submitInfo.pWaitDstStageMask = waitStages;

    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = buffer;

    VkSemaphore signalSemaphores[] = { renderFinishedSemaphores[currentFrame] };
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = signalSemaphores;

    g_queueSubmit(std::get<0>(m_vulkanDevice->GetQueues()), 1, &submitInfo, inFlightFences[currentFrame]);

    VkPresentInfoKHR presentInfo{};
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = signalSemaphores;
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &m_vulkanSwapChain;
    presentInfo.pImageIndices = imageIndex;

    ret = g_queuePresentKHR(std::get<1>(m_vulkanDevice->GetQueues()), &presentInfo);

    currentFrame = (currentFrame + 1) % MAX_FRAMES_IN_FLIGHT;

    return ret;
}


void ZenithVK::Graphics::Swapchain::createImage(uint32_t width, uint32_t height, VkFormat format,
                                             VkImageTiling tiling, VkImageUsageFlags usage,
                                             VkMemoryPropertyFlags properties, VkImage &image,
                                             VkDeviceMemory &imageMemory) {

    const auto findMemoryType = [&](u32 typeFilter, VkMemoryPropertyFlags properties) -> u32 {
        VkPhysicalDeviceMemoryProperties memProperties;
        g_getPhysicalDeviceMemoryProperties(m_vulkanDevice->GetPhysicalDevice(), &memProperties);

        for (uint32_t i = 0; i < memProperties.memoryTypeCount; i++) {
            if ((typeFilter & (1 << i)) &&
                (memProperties.memoryTypes[i].propertyFlags & properties) == properties) {
                return i;
            }
        }

        throw std::runtime_error("failed to find suitable memory type!");
    };

    VkImageCreateInfo imageInfo{};
    imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.extent.width = width;
    imageInfo.extent.height = height;
    imageInfo.extent.depth = 1;
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.format = format;
    imageInfo.tiling = tiling;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    imageInfo.usage = usage;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

    if (g_createImage(m_vulkanDevice->GetDevice(), &imageInfo, nullptr, &image) != VK_SUCCESS) {
        throw std::runtime_error("failed to create image!");
    }

    VkMemoryRequirements memRequirements;
    g_getImageMemoryRequirements(m_vulkanDevice->GetDevice(), image, &memRequirements);

    VkMemoryAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    allocInfo.allocationSize = memRequirements.size;
    allocInfo.memoryTypeIndex = findMemoryType(memRequirements.memoryTypeBits, properties);

    if (g_allocateMemory(m_vulkanDevice->GetDevice(), &allocInfo, nullptr, &imageMemory) != VK_SUCCESS) {
        throw std::runtime_error("failed to allocate image memory!");
    }

    g_bindImageMemory(m_vulkanDevice->GetDevice(), image, imageMemory, 0);
}

void ZenithVK::Graphics::Swapchain::transitionImageLayout(VkImage image, VkFormat format,
        VkImageLayout oldLayout, VkImageLayout newLayout) {
    VkCommandBuffer commandBuffer = m_vulkanCommandBuffers->beginSingleTimeCommands();

    VkImageMemoryBarrier barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;

    auto hasStencilComponent = [](VkFormat format) {
        return format == VK_FORMAT_D32_SFLOAT_S8_UINT || format == VK_FORMAT_D24_UNORM_S8_UINT;
    };

    if (newLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL) {
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;

        if (hasStencilComponent(format)) {
            barrier.subresourceRange.aspectMask |= VK_IMAGE_ASPECT_STENCIL_BIT;
        }
    } else {
        barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    }

    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;

    VkPipelineStageFlags sourceStage;
    VkPipelineStageFlags destinationStage;

    if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED &&
        newLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) {
        barrier.srcAccessMask = 0;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;

        sourceStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        destinationStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    } else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL && newLayout ==
                                                                    VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

        sourceStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        destinationStage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    } else if (oldLayout == VK_IMAGE_LAYOUT_UNDEFINED && newLayout ==
                                                         VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL) {
        barrier.srcAccessMask = 0;
        barrier.dstAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

        sourceStage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        destinationStage = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
    } else {
        throw std::invalid_argument("unsupported layout transition!");
    }

    g_cmdPipelineBarrier(
            commandBuffer,
            sourceStage, destinationStage,
            0,
            0, nullptr,
            0, nullptr,
            1, &barrier
    );

    m_vulkanCommandBuffers->endSingleTimeCommands(commandBuffer);
}

void
ZenithVK::Graphics::Swapchain::copyBufferToImage(VkBuffer buffer, VkImage image, uint32_t width,
                                                 uint32_t height) {
    auto commandBuffer = m_vulkanCommandBuffers->beginSingleTimeCommands();

    VkBufferImageCopy region{};
    region.bufferOffset = 0;
    region.bufferRowLength = 0;
    region.bufferImageHeight = 0;

    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.mipLevel = 0;
    region.imageSubresource.baseArrayLayer = 0;
    region.imageSubresource.layerCount = 1;

    region.imageOffset = {0, 0, 0};
    region.imageExtent = {
            width,
            height,
            1
    };

    g_cmdCopyBufferToImage(
            commandBuffer,
            buffer,
            image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1,
            &region
    );

    m_vulkanCommandBuffers->endSingleTimeCommands(commandBuffer);
}


