#pragma once

#include "core/engine.h"

namespace types {
    class any_vector {
    public:
        any_vector();

        std::any storage;
        void* data;
        size_t elementSize;
        size_t length;
        std::type_index type;

        template <typename T>
        static any_vector make(const std::vector<T>& vec) {
            any_vector a;
            a.storage = vec;
            a.data = std::any_cast<const std::vector<T>&>(a.storage).data();
            a.elementSize = sizeof(T);
            a.length = vec.size();
            a.type = typeid(T);
            return a;
        }

        size_t bytes() const { return elementSize * length; }
    };
}

namespace ZenithVK::Graphics {

    class Util {
    public:
        struct Log {
            Log(const int& prio, std::string  tag) : m_priority(prio), m_tag(std::move(tag)) {};

            template<typename... Args>
            Log& operator>>(Args&&... args) {
                (m_oss << ... << args);

                __android_log_print(m_priority, m_tag.c_str(), "%s", m_oss.str().c_str());

                return *this;
            }

            static Log GetLog(const int& prio, const std::string& tag) {
                return Log(prio, tag);
            }

        private:
            int m_priority{};
            std::string m_tag{};
            std::ostringstream m_oss;
        };

        static void CHECK_VK_RESULT(VkResult result, const std::string& label, const std::function<void()>& extraBlock) {
            const auto toString = [] (VkResult result) -> std::string {
                switch (result) {
                    case VK_SUCCESS: return "VK_SUCCESS";
                    case VK_NOT_READY: return "VK_NOT_READY";
                    case VK_TIMEOUT: return "VK_TIMEOUT";
                    case VK_EVENT_SET: return "VK_EVENT_SET";
                    case VK_EVENT_RESET: return "VK_EVENT_RESET";
                    case VK_INCOMPLETE: return "VK_INCOMPLETE";
                    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
                    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
                    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
                    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
                    case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
                    case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
                    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
                    case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
                    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
                    case VK_ERROR_TOO_MANY_OBJECTS: return "VK_ERROR_TOO_MANY_OBJECTS";
                    case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
                    case VK_ERROR_FRAGMENTED_POOL: return "VK_ERROR_FRAGMENTED_POOL";
                    case VK_ERROR_UNKNOWN: return "VK_ERROR_UNKNOWN";
                    case VK_ERROR_OUT_OF_POOL_MEMORY: return "VK_ERROR_OUT_OF_POOL_MEMORY";
                    case VK_ERROR_INVALID_EXTERNAL_HANDLE: return "VK_ERROR_INVALID_EXTERNAL_HANDLE";
                    case VK_ERROR_FRAGMENTATION: return "VK_ERROR_FRAGMENTATION";
                    case VK_ERROR_INVALID_OPAQUE_CAPTURE_ADDRESS: return "VK_ERROR_INVALID_OPAQUE_CAPTURE_ADDRESS";
                    case VK_PIPELINE_COMPILE_REQUIRED: return "VK_PIPELINE_COMPILE_REQUIRED";
                    case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
                    case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
                    case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
                    case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
                    case VK_ERROR_INCOMPATIBLE_DISPLAY_KHR: return "VK_ERROR_INCOMPATIBLE_DISPLAY_KHR";
                    case VK_ERROR_VALIDATION_FAILED_EXT: return "VK_ERROR_VALIDATION_FAILED_EXT";
                    case VK_ERROR_INVALID_SHADER_NV: return "VK_ERROR_INVALID_SHADER_NV";
                    case VK_ERROR_IMAGE_USAGE_NOT_SUPPORTED_KHR: return "VK_ERROR_IMAGE_USAGE_NOT_SUPPORTED_KHR";
                    case VK_ERROR_VIDEO_PICTURE_LAYOUT_NOT_SUPPORTED_KHR: return "VK_ERROR_VIDEO_PICTURE_LAYOUT_NOT_SUPPORTED_KHR";
                    case VK_ERROR_VIDEO_PROFILE_OPERATION_NOT_SUPPORTED_KHR: return "VK_ERROR_VIDEO_PROFILE_OPERATION_NOT_SUPPORTED_KHR";
                    case VK_ERROR_VIDEO_PROFILE_FORMAT_NOT_SUPPORTED_KHR: return "VK_ERROR_VIDEO_PROFILE_FORMAT_NOT_SUPPORTED_KHR";
                    case VK_ERROR_VIDEO_PROFILE_CODEC_NOT_SUPPORTED_KHR: return "VK_ERROR_VIDEO_PROFILE_CODEC_NOT_SUPPORTED_KHR";
                    case VK_ERROR_VIDEO_STD_VERSION_NOT_SUPPORTED_KHR: return "VK_ERROR_VIDEO_STD_VERSION_NOT_SUPPORTED_KHR";
                    case VK_ERROR_INVALID_DRM_FORMAT_MODIFIER_PLANE_LAYOUT_EXT: return "VK_ERROR_INVALID_DRM_FORMAT_MODIFIER_PLANE_LAYOUT_EXT";
                    case VK_ERROR_NOT_PERMITTED_KHR: return "VK_ERROR_NOT_PERMITTED_KHR";
                    case VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT: return "VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT";
                    case VK_THREAD_IDLE_KHR: return "VK_THREAD_IDLE_KHR";
                    case VK_THREAD_DONE_KHR: return "VK_THREAD_DONE_KHR";
                    case VK_OPERATION_DEFERRED_KHR: return "VK_OPERATION_DEFERRED_KHR";
                    case VK_OPERATION_NOT_DEFERRED_KHR: return "VK_OPERATION_NOT_DEFERRED_KHR";
                    case VK_ERROR_INVALID_VIDEO_STD_PARAMETERS_KHR: return "VK_ERROR_INVALID_VIDEO_STD_PARAMETERS_KHR";
                    case VK_ERROR_COMPRESSION_EXHAUSTED_EXT: return "VK_ERROR_COMPRESSION_EXHAUSTED_EXT";
                    case VK_ERROR_INCOMPATIBLE_SHADER_BINARY_EXT: return "VK_ERROR_INCOMPATIBLE_SHADER_BINARY_EXT";
                    case VK_RESULT_MAX_ENUM: return "VK_RESULT_MAX_ENUM";
                    default: return "VK_RESULT_UNKNOWN";
                }
            };



            if(result != VK_SUCCESS) {
                // before call the extra block for extra actions
                extraBlock();
                Util::Log::GetLog(ANDROID_LOG_ERROR, "shader module") >> "Failed to create " >> label >> " with code: " >> toString(result);
                throw std::runtime_error("Failed to create " + label + "with code: " + toString(result));
            }
        }
    };

}