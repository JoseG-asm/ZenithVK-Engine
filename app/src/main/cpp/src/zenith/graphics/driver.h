#pragma once

#include "core/engine.h"

namespace ZenithVK::Graphics {
    class Driver {
    public:
        Driver(const Driver&) = delete;
        Driver& operator=(const Driver&) = delete;

        template<class VkFunctionType>
        VkFunctionType GetProcAddr(const char *pName) {
            auto function = reinterpret_cast<VkFunctionType>(dlsym(m_libraryHandle.get(), pName));
            if (!function) throw std::runtime_error(std::string("Missing Vulkan loader function: ") + pName);
            return function;
        }

        template<class T>
        T GetInstanceFunction(VkInstance instance, const char* name) const {
            auto function = reinterpret_cast<T>(m_globalFunctions.g_getInstanceProcAddr(instance, name));
            if (!function) throw std::runtime_error(std::string("Missing Vulkan instance function: ") + name);
            return function;
        }

        struct GFunctions {
            PFN_vkCreateInstance g_createInstance;
            PFN_vkEnumerateInstanceVersion g_enumerateInstanceVersion;
            PFN_vkGetInstanceProcAddr g_getInstanceProcAddr;
            PFN_vkEnumerateInstanceLayerProperties g_enumerateInstanceLayerProperties;
        };

        GFunctions m_globalFunctions{};

        static Driver& GetDriver() {
            static Driver instance;
            return instance;
        }

    private:
        Driver();
        std::unique_ptr<void, decltype(&dlclose)> m_libraryHandle{nullptr, dlclose};
    };
}