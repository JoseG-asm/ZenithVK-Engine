#pragma once

// jni/android libraries
#include <jni.h>
#include <android/native_window_jni.h>
#include <android/asset_manager_jni.h>
#include <android/log.h>
#include <android/imagedecoder.h>

// std
#include <string>
#include <memory>
#include <string_view>
#include <format>
#include <functional>
#include <utility>
#include <iostream>
#include <sys/stat.h>
#include <fstream>
#include <sstream>
#include <ostream>
#include <ranges>
#include <expected>
#include <stdexcept>
#include <thread>
#include <thread>
#include <random>
#include <type_traits>
#include <variant>
#include <chrono>
#include <dlfcn.h>
#include <concepts>
#include <optional>
#include <typeindex>
#include <vector>
#include <set>
#include <any>

#include "graphics/renderer_config.h"

// glm
#define GLM_FORCE_RADIANS
#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

// stb image loader
#include "stb_image.h"

// project
#include "types.h"

// vulkan
#include "vulkan/vulkan.h"
#include <vulkan/vulkan_android.h>

namespace ZenithVK::Core {
    // foward declarations
    class Application;

    /**
     * same concept specialization
     * @tparam A first type
     * @tparam B second type
     */
    template<typename A, typename B>
    concept Same = std::is_same_v<A, B>;

    class IEngine {
    public:
        IEngine()  = default;
        virtual ~IEngine() = default;

        virtual void run() = 0;
    };

    class Engine : public IEngine {
    public:
        /// `config` carries the renderer preferences; the defaults match the previous behavior.
        Engine(ANativeWindow* androidWindow, const std::string& assetDirectory,
               const Graphics::RendererConfig& config = Graphics::RendererConfig{});
        ~Engine() override;

        void run() override;

    private:
        std::unique_ptr<Application> m_applicationInstance;
    };
}