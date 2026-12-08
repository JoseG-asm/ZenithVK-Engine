#include "sampler2d.h"

#include "graphics/devices/device.h"
#include "graphics/driver.h"
#include "graphics/util.h"

ZenithVK::Graphics::Sampler2D::Sampler2D(ZenithVK::Graphics::Device *device,
                                        const RendererConfig::Requested& requested)
        : m_vulkanDevice(device), m_config(requested) {
    m_createSampler = Driver::GetDriver().GetProcAddr<PFN_vkCreateSampler>("vkCreateSampler");
    m_destroySampler = Driver::GetDriver().GetProcAddr<PFN_vkDestroySampler>("vkDestroySampler");

    createTextureSampler();
}

ZenithVK::Graphics::Sampler2D::~Sampler2D() {
    m_destroySampler(m_vulkanDevice->GetDevice(), m_vulkanSampler, nullptr);
}

void ZenithVK::Graphics::Sampler2D::createTextureSampler() {
    VkSamplerCreateInfo samplerInfo{};
    samplerInfo.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerInfo.magFilter = VK_FILTER_NEAREST;
    samplerInfo.minFilter = VK_FILTER_NEAREST;
    samplerInfo.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerInfo.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    const float deviceLimit = m_vulkanDevice->GetProperties().limits.maxSamplerAnisotropy;
    m_anisotropicFiltering = RendererConfig::negotiateAnisotropy(m_config,
            m_vulkanDevice->GetEnabledFeatures().samplerAnisotropy, deviceLimit);
    m_maxAnisotropy = m_anisotropicFiltering
            ? RendererConfig::negotiateMaxAnisotropy(m_config, deviceLimit) : 1.0f;
    samplerInfo.anisotropyEnable = m_anisotropicFiltering;
    samplerInfo.maxAnisotropy = m_maxAnisotropy;
    samplerInfo.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
    samplerInfo.unnormalizedCoordinates = VK_FALSE;
    samplerInfo.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    samplerInfo.mipLodBias = 0.0f;
    samplerInfo.minLod = 0.0f;
    samplerInfo.maxLod = 0.0f;
    samplerInfo.compareEnable = VK_FALSE;
    samplerInfo.compareOp = VK_COMPARE_OP_ALWAYS;

    Util::CHECK_VK_RESULT(m_createSampler(m_vulkanDevice->GetDevice(), &samplerInfo, nullptr, &m_vulkanSampler), "sampler", [] () {});
    __android_log_print(ANDROID_LOG_INFO, Util::VULKAN_LOG_TAG,
                        "Sampler requestedAnisotropy=%u negotiatedAnisotropy=%u maxAnisotropy=%.1f requestedLevel=%.1f",
                        m_config.anisotropicFiltering ? 1u : 0u, m_anisotropicFiltering ? 1u : 0u,
                        m_maxAnisotropy, m_config.maxAnisotropy);
}

