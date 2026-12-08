# For more information about using CMake with Android Studio, read the
# documentation: https://d.android.com/studio/projects/add-native-code.html.
# For more examples on how to use CMake, see https://github.com/android/ndk-samples.

# Sets the minimum CMake version required for this project.
cmake_minimum_required(VERSION 3.22.1)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Declares the project name. The project name can be accessed via ${ PROJECT_NAME},
# Since this is the top level CMakeLists.txt, the project name is also accessible
# with ${CMAKE_PROJECT_NAME} (both CMake variables are in-sync within the top level
# build script scope).
project("zenithengine")

# Creates and names a library, sets it as either STATIC
# or SHARED, and provides the relative paths to its source code.
# You can define multiple libraries, and CMake builds them for you.
# Gradle automatically packages shared libraries with your APK.
#
# In this top level CMakeLists.txt, ${CMAKE_PROJECT_NAME} is used to define
# the target library name; in the sub-module's CMakeLists.txt, ${PROJECT_NAME}
# is preferred for the same purpose.
#
# In order to load a library into your app from Java/Kotlin, you must call
# System.loadLibrary() and pass the name of the library defined here;
# for GameActivity/NativeActivity derived applications, the same library name must be
# used in the AndroidManifest.xml file.
set(ZENITH_SOURCES
        # android
        src/zenith/android/surface_android.cpp
        src/zenith/android/surface_android.h

        # core
        src/zenith/core/engine.cpp
        src/zenith/core/engine.h
        src/zenith/core/application.cpp
        src/zenith/core/application.h
        src/zenith/core/log.h
        src/zenith/core/types.h

        # components
        src/zenith/core/components/renderable.cpp
        src/zenith/core/components/renderable.h
        src/zenith/core/components/transform.cpp
        src/zenith/core/components/transform.h
        src/zenith/core/components/scene.cpp
        src/zenith/core/components/scene.h
        src/zenith/core/components/camera.cpp
        src/zenith/core/components/camera.h
        src/zenith/core/components/entity.cpp
        src/zenith/core/components/entity.h
        src/zenith/core/components/component_manager.cpp
        src/zenith/core/components/component_manager.h
        src/zenith/core/components/mesh_manager.cpp
        src/zenith/core/components/mesh_manager.h
        src/zenith/core/components/command_encoder.cpp
        src/zenith/core/components/command_encoder.h

        # graphics
        # vulkan devices
        src/zenith/graphics/devices/instance.cpp
        src/zenith/graphics/devices/instance.h
        src/zenith/graphics/devices/physical_device.cpp
        src/zenith/graphics/devices/physical_device.h
        src/zenith/graphics/devices/device.cpp
        src/zenith/graphics/devices/device.h

        # vulkan pipelines
        src/zenith/graphics/pipelines/pipeline.cpp
        src/zenith/graphics/pipelines/pipeline.h
        src/zenith/graphics/pipelines/shader.cpp
        src/zenith/graphics/pipelines/shader.h

        # vulkan renderpasses
        src/zenith/graphics/renderpass/swapchain.cpp
        src/zenith/graphics/renderpass/swapchain.h
        src/zenith/graphics/renderpass/renderpass.cpp
        src/zenith/graphics/renderpass/renderpass.h
        src/zenith/graphics/renderpass/framebuffer.cpp
        src/zenith/graphics/renderpass/framebuffer.h

        # command buffers/pools and buffers
        src/zenith/graphics/commandbuffers/commandbuffer.cpp
        src/zenith/graphics/commandbuffers/commandbuffer.h
        src/zenith/graphics/commandbuffers/commandpool.cpp
        src/zenith/graphics/commandbuffers/commandpool.h
        src/zenith/graphics/buffers/buffer.cpp
        src/zenith/graphics/buffers/buffer.h
        src/zenith/graphics/buffers/depthbuffer.cpp
        src/zenith/graphics/buffers/depthbuffer.h

        # descriptors
        src/zenith/graphics/descriptors/descriptorset.cpp
        src/zenith/graphics/descriptors/descriptorset.h

        # aliasing methods
        src/zenith/graphics/antialiasing/msaa.cpp
        src/zenith/graphics/antialiasing/msaa.h

        # misc
        src/zenith/graphics/assets_manager.cpp
        src/zenith/graphics/assets_manager.h
        src/zenith/graphics/driver.cpp
        src/zenith/graphics/driver.h
        src/zenith/graphics/util.h
        src/zenith/graphics/stb_image_lib.cpp

        # texture loader
        src/zenith/graphics/textures/texture.cpp
        src/zenith/graphics/textures/texture.h
        src/zenith/graphics/textures/sampler2d.cpp
        src/zenith/graphics/textures/sampler2d.h

        # batched uploads
        src/zenith/graphics/uploads/uploader.cpp
        src/zenith/graphics/uploads/uploader.h

        #renderer
        src/zenith/graphics/renderer.cpp
        src/zenith/graphics/renderer.h

        # benchmark
        src/zenith/graphics/benchmark.cpp
        src/zenith/graphics/benchmark.h

        # jni methods
        native-lib.cpp
)

# stb image
include_directories(${CMAKE_CURRENT_SOURCE_DIR}/deps/stb)
add_subdirectory(deps/glm)

add_library(stb_image STATIC src/zenith/graphics/stb_image_lib.cpp)
add_library(${CMAKE_PROJECT_NAME} SHARED ${ZENITH_SOURCES})

option(ZENITHVK_ENABLE_VULKAN_VALIDATION "Enable opt-in Vulkan validation and diagnostics" OFF)
option(ZENITHVK_GPU_TIMING "Measure render pass GPU time using timestamp queries" OFF)
set(ZENITHVK_MAX_SAMPLES "64" CACHE STRING "Upper bound on coverage samples")
if(NOT ZENITHVK_MAX_SAMPLES MATCHES "^(1|2|4|8|16|32|64)$")
    message(FATAL_ERROR "zenithvkMaxSamples must be one of 1, 2, 4, 8, 16, 32 or 64")
endif()
option(ZENITHVK_SAMPLE_SHADING "Use full sample shading when supported" ON)
option(ZENITHVK_BENCHMARK "Log per-phase frame percentiles and the measured environment" OFF)
set(ZENITHVK_SWAPCHAIN_IMAGES "0" CACHE STRING "Benchmark-only override of the requested swapchain image count")
if(NOT ZENITHVK_SWAPCHAIN_IMAGES MATCHES "^[0-9]+$")
    message(FATAL_ERROR "zenithvkSwapchainImages must be a non-negative integer")
endif()
message(STATUS "ZenithVK native options: validation=${ZENITHVK_ENABLE_VULKAN_VALIDATION} gpuTiming=${ZENITHVK_GPU_TIMING} maxSamples=${ZENITHVK_MAX_SAMPLES} sampleShading=${ZENITHVK_SAMPLE_SHADING} benchmark=${ZENITHVK_BENCHMARK} swapchainImages=${ZENITHVK_SWAPCHAIN_IMAGES}")
target_compile_definitions(${CMAKE_PROJECT_NAME}
        PRIVATE ZENITHVK_ENABLE_VULKAN_VALIDATION=$<BOOL:${ZENITHVK_ENABLE_VULKAN_VALIDATION}>
                ZENITHVK_GPU_TIMING=$<BOOL:${ZENITHVK_GPU_TIMING}>
                ZENITHVK_MAX_SAMPLES=${ZENITHVK_MAX_SAMPLES}
                ZENITHVK_SAMPLE_SHADING=$<BOOL:${ZENITHVK_SAMPLE_SHADING}>
                ZENITHVK_BENCHMARK=$<BOOL:${ZENITHVK_BENCHMARK}>
                ZENITHVK_SWAPCHAIN_IMAGES=${ZENITHVK_SWAPCHAIN_IMAGES})

# Specifies libraries CMake should link to your target library. You
# can link libraries from various origins, such as libraries defined in this
# build script, prebuilt third-party libraries, or Android system libraries.
target_include_directories(${CMAKE_PROJECT_NAME} PUBLIC src/zenith deps/stb deps/libjpeg-turbo)
target_include_directories(${CMAKE_PROJECT_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/deps/stb)
target_link_libraries(${CMAKE_PROJECT_NAME}
        # List libraries link to the target library
        android
        glm::glm
        stb_image
        log)
