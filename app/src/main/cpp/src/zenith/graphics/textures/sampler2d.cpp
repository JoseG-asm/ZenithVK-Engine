#include "sampler2d.h"

#include "graphics/devices/device.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::Sampler2D::Sampler2D(ZenithVK::Graphics::Device *device) : m_vulkanDevice(device) {
    m_createSampler = Driver::GetDriver().GetProcAddr<PFN_vkCreateSampler>("vkCreateSampler");
    m_destroySampler = Driver::GetDriver().GetProcAddr<PFN_vkDestroySampler>("vkDestroySampler");
    m_getPhysicalDeviceProperties = Driver::GetDriver().GetProcAddr<PFN_vkGetPhysicalDeviceProperties>("vkGetPhysicalDeviceProperties");

    createTextureSampler();
}

ZenithVK::Graphics::Sampler2D::~Sampler2D() {
    m_destroySampler(m_vulkanDevice->GetDevice(), m_vulkanSampler, nullptr);
}

void ZenithVK::Graphics::Sampler2D::createTextureSampler() {
    VkPhysicalDeviceProperties maxAniso{};
    m_getPhysicalDeviceProperties(m_vulkanDevice->GetPhysicalDevice(), &maxAniso);

    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = VK_FILTER_NEAREST;
    samplerInfo.minFilter = VK_FILTER_NEAREST;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.anisotropyEnable = VK_TRUE;
    samplerInfo.maxAnisotropy = maxAniso.limits.maxSamplerAnisotropy;
    samplerInfo.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
    samplerInfo.unnormalizedCoordinates = VK_FALSE;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    samplerInfo.mipLodBias = 0.0f;
    samplerInfo.minLod = 0.0f;
    samplerInfo.maxLod = 0.0f;
    samplerInfo.compareEnable = VK_FALSE;
    samplerInfo.compareOp = VK_COMPARE_OP_ALWAYS;

    Util::CHECK_VK_RESULT(m_createSampler(m_vulkanDevice->GetDevice(), &samplerInfo, nullptr, &m_vulkanSampler), "sampler", [] () {});
}

