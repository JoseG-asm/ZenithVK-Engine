
#include "framebuffer.h"

#include "graphics/devices/device.h"
#include "graphics/renderpass/renderpass.h"
#include "graphics/buffers/depthbuffer.h"
#include "graphics/renderpass/swapchain.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::Framebuffer::Framebuffer(Swapchain *chain, Device *device, DepthBuffer* depthBuffer) : m_vulkanSwapChain(chain), m_vulkanDevice(device), m_vulkanDepthBuffer(depthBuffer) {
    createFramebuffers();
}


ZenithVK::Graphics::Framebuffer::~Framebuffer() {
    auto destroyFramebuffer=  Driver::GetDriver().GetProcAddr<PFN_vkDestroyFramebuffer>("vkDestroyFramebuffer");

    for (size_t i = 0; i < m_swapChainFramebuffers.size(); ++i) {
        destroyFramebuffer(m_vulkanDevice->GetDevice(), m_swapChainFramebuffers[i], nullptr);
    }

}

void ZenithVK::Graphics::Framebuffer::createFramebuffers() {
    auto createFramebuffer = Driver::GetDriver().GetProcAddr<PFN_vkCreateFramebuffer>("vkCreateFramebuffer");

    auto imageCount = m_vulkanSwapChain->GetSwapchainDetails().imageCount;
    m_swapChainFramebuffers.resize(imageCount);
    for (size_t i = 0; i < imageCount; i++) {
        std::array<VkImageView, 2> attachments = {m_vulkanSwapChain->GetImageViews()[i], m_vulkanDepthBuffer->GetDepthBufferImageView()};

        VkExtent2D swapChainExtent = m_vulkanSwapChain->GetSwapchainDetails().extent;
        VkFramebufferCreateInfo framebufferInfo = {};
        framebufferInfo.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        framebufferInfo.renderPass = m_vulkanSwapChain->GetRenderPass();
        framebufferInfo.attachmentCount = static_cast<uint32_t>(attachments.size());
        framebufferInfo.pAttachments = attachments.data();
        framebufferInfo.width = swapChainExtent.width;
        framebufferInfo.height = swapChainExtent.height;
        framebufferInfo.layers = 1;

        Util::CHECK_VK_RESULT(createFramebuffer(
                m_vulkanDevice->GetDevice(),
                &framebufferInfo,
                nullptr,
                &m_swapChainFramebuffers[i]), "framebuffer", [] () {

        });
    }

}

