#include "renderpass.h"
#include "graphics/devices/device.h"
#include "swapchain.h"
#include "graphics/buffers/depthbuffer.h"
#include "graphics/antialiasing/msaa.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::Renderpass::Renderpass(Device *device, Swapchain *swapchain, DepthBuffer* depthBuffer) : m_vulkanDevice(device), m_targetSwapchain(swapchain), m_vulkanDepthBuffer(depthBuffer) {
    m_createRenderPass = Driver::GetDriver().GetProcAddr<PFN_vkCreateRenderPass>("vkCreateRenderPass");
    m_destroyRenderPass = Driver::GetDriver().GetProcAddr<PFN_vkDestroyRenderPass>("vkDestroyRenderPass");

    createRenderPass();
}


ZenithVK::Graphics::Renderpass::~Renderpass() {
    m_destroyRenderPass(m_vulkanDevice->GetDevice(), m_vulkanRenderpass, nullptr);
}

void ZenithVK::Graphics::Renderpass::createRenderPass() {

    VkAttachmentDescription depthAttachment{};
    depthAttachment.format = m_vulkanDepthBuffer->GetDepthBufferFormat();
    depthAttachment.samples = m_targetSwapchain->GetAntialiasingMethod<Msaa>()->GetSamplesCount();
    depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depthAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depthAttachment.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference depthAttachmentRef{};
    depthAttachmentRef.attachment = 1;
    depthAttachmentRef.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentDescription colorAttachmentResolve{};
    colorAttachmentResolve.format = m_targetSwapchain->GetSwapchainDetails().format.format;
    colorAttachmentResolve.samples = VK_SAMPLE_COUNT_1_BIT;
    colorAttachmentResolve.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachmentResolve.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachmentResolve.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachmentResolve.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachmentResolve.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colorAttachmentResolve.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentReference colorAttachmentResolveRef{};
    colorAttachmentResolveRef.attachment = 2;
    colorAttachmentResolveRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkAttachmentDescription colorAttachment = {};
    colorAttachment.format = m_targetSwapchain->GetSwapchainDetails().format.format;
    colorAttachment.samples = m_targetSwapchain->GetAntialiasingMethod<Msaa>()->GetSamplesCount();
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    // Above 1x the resolve attachment is the consumed output; the multisampled contents have no
    // reader afterwards, so discarding them avoids writing the tile back to memory. The resolve
    // mode and the store operation are independent, so this is valid and does not affect the
    // resolved values. At 1x this attachment is the swapchain image itself and must be stored.
    colorAttachment.storeOp = colorAttachment.samples != VK_SAMPLE_COUNT_1_BIT ? VK_ATTACHMENT_STORE_OP_DONT_CARE
                                                                              : VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colorAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colorAttachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    const bool multisampled = colorAttachment.samples != VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.finalLayout = multisampled ? VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentReference colorAttachmentRef = {};
    colorAttachmentRef.attachment = 0;
    colorAttachmentRef.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pResolveAttachments = multisampled ? &colorAttachmentResolveRef : nullptr;
    subpass.pColorAttachments = &colorAttachmentRef;
    subpass.pDepthStencilAttachment = &depthAttachmentRef;

    VkSubpassDependency dependency = {};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
                              VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    dependency.dstStageMask = dependency.srcStageMask;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
                               VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    std::array<VkAttachmentDescription, 3> attachments = {colorAttachment, depthAttachment, colorAttachmentResolve};
    VkRenderPassCreateInfo renderPassInfo{};
    renderPassInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    renderPassInfo.attachmentCount = multisampled ? 3u : 2u;
    renderPassInfo.pAttachments = attachments.data();
    renderPassInfo.subpassCount = 1;
    renderPassInfo.pSubpasses = &subpass;
    renderPassInfo.dependencyCount = 1;
    renderPassInfo.pDependencies = &dependency;

    Util::CHECK_VK_RESULT(m_createRenderPass(m_vulkanDevice->GetDevice(), &renderPassInfo, nullptr, &m_vulkanRenderpass), "renderpass", [] () {});
}
