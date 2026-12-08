
#include "framebuffer.h"

#include "graphics/devices/device.h"
#include "graphics/renderpass/renderpass.h"
#include "graphics/buffers/depthbuffer.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/antialiasing/msaa.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::Framebuffer::Framebuffer(Swapchain *chain, Device *device, DepthBuffer* depthBuffer) : m_vulkanSwapChain(chain), m_vulkanDevice(device), m_vulkanDepthBuffer(depthBuffer) {
    m_createFramebuffer = Driver::GetDriver().GetProcAddr<PFN_vkCreateFramebuffer>("vkCreateFramebuffer");
    m_destroyFramebuffer=  Driver::GetDriver().GetProcAddr<PFN_vkDestroyFramebuffer>("vkDestroyFramebuffer");

    try {
        createFramebuffers();
    } catch (...) {
        destroyFramebuffers();
        throw;
    }
}


ZenithVK::Graphics::Framebuffer::~Framebuffer() {
    destroyFramebuffers();
}

void ZenithVK::Graphics::Framebuffer::destroyFramebuffers() noexcept {
    for (VkFramebuffer framebuffer : m_swapChainFramebuffers) {
        m_destroyFramebuffer(m_vulkanDevice->GetDevice(), framebuffer, nullptr);
    }
    // Clearing the list keeps the release path safe if it ever runs twice.
    m_swapChainFramebuffers.clear();
}

void ZenithVK::Graphics::Framebuffer::createFramebuffers() {

    auto imageCount = m_vulkanSwapChain->GetSwapchainDetails().imageCount;
    m_swapChainFramebuffers.reserve(imageCount);
    const auto* msaa = m_vulkanSwapChain->GetAntialiasingMethod<Msaa>();
    const bool multisampled = msaa->GetSamplesCount() != VK_SAMPLE_COUNT_1_BIT;
    for (size_t i = 0; i < imageCount; i++) {
        const VkImageView target = m_vulkanSwapChain->GetImageViews()[i];
        const std::array attachments{multisampled ? msaa->GetColorImageViewMsaa() : target,
                                     m_vulkanDepthBuffer->GetDepthBufferImageView(), target};

        VkExtent2D swapChainExtent = m_vulkanSwapChain->GetSwapchainDetails().extent;
        VkFramebufferCreateInfo framebufferInfo = {};
        framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebufferInfo.renderPass = m_vulkanSwapChain->GetRenderPass();
        framebufferInfo.attachmentCount = multisampled ? 3u : 2u;
        framebufferInfo.pAttachments = attachments.data();
        framebufferInfo.width = swapChainExtent.width;
        framebufferInfo.height = swapChainExtent.height;
        framebufferInfo.layers = 1;

        VkFramebuffer framebuffer = VK_NULL_HANDLE;
        Util::CHECK_VK_RESULT(m_createFramebuffer(m_vulkanDevice->GetDevice(), &framebufferInfo, nullptr, &framebuffer),
                              "vkCreateFramebuffer");
        m_swapChainFramebuffers.push_back(framebuffer);
    }

}

