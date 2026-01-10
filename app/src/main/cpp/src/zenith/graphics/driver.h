#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class Driver {
    public:
        Driver();

        ~Driver();

        const std::string VULKAN_PATH = "system/lib64/libvulkan.so";

        std::function<void(const char *)> open = [&](const char *libPath) {
            m_libraryHandle = dlopen(libPath, RTLD_LAZY | RTLD_LOCAL);
        };

        std::function<void(void *)> close = [](void *libPath) {
            dlclose(libPath);
        };

        template<class VkFunctionType>
        VkFunctionType GetProcAddr(const char *pName) {
            VkFunctionType pfn = reinterpret_cast<VkFunctionType>(dlsym(m_libraryHandle, pName));
            return (pfn != nullptr) ? pfn : nullptr;
        }

        struct GFunctions {
            PFN_vkCreateInstance g_createInstance;
            PFN_vkEnumerateInstanceVersion g_enumerateInstanceVersion;
            PFN_vkGetInstanceProcAddr g_getInstanceProcAddr;
            PFN_vkEnumerateInstanceLayerProperties g_enumerateInstanceLayerProperties;
        };

        GFunctions m_globalFunctions;

        static Driver& GetDriver() {
            static Driver instance;
            return instance;
        }

    private:
        void *m_libraryHandle = nullptr;
    };
}