#pragma once

#include "core/engine.h"
#include "graphics/buffers/buffer.h"

#include <cstring>
#include <memory>
#include <vector>

// forward declarations
namespace ZenithVK::Graphics {
    class Buffer;
    class Device;
    class Swapchain;
}

namespace ZenithVK::Graphics {
    /**
     * Per-image host-visible arena that stores one model matrix per draw.
     *
     * Before this arena every Transform component owned N uniform buffers and N descriptor sets, so a
     * scene with R objects and N swapchain images allocated 2 * R * N uniform buffers and descriptor
     * sets. The arena keeps one persistently mapped buffer per image and hands out fixed-size slots;
     * the draw binds the image's dynamic descriptor set once and selects a slot through a dynamic
     * uniform offset. Static objects skip the copy because the cached matrix is compared first.
     *
     * Slot contents survive across frames: a slot is only rewritten when the owning object's model
     * matrix changes, which keeps transform-only updates from touching command buffers.
     *
     * Single-threaded, like the rest of the recording path. Growth must happen while no submitted
     * A submitted command buffer may still read the arena, so growth keeps the previous generation in
     * the retired list until the owning frame slots retire it through Scene's RetirementQueue.
     */
    class TransformArena {
    public:
        TransformArena(Device* device, Swapchain* swapchain, u32 capacity);
        ~TransformArena();

        TransformArena(const TransformArena&) = delete;
        TransformArena& operator=(const TransformArena&) = delete;
        TransformArena(TransformArena&&) = delete;
        TransformArena& operator=(TransformArena&&) = delete;

        /// Writes `model` into `slot` for `image`; a byte-identical matrix is a no-op.
        void write(u32 image, u32 slot, const glm::mat4& model);

        /// Writes a contiguous run of slots in one pass. When the negotiated stride equals the matrix
        /// size this is a single memcpy; otherwise each slot is copied at its aligned offset. The
        /// last-write cache is refreshed so later single writes keep their skip semantics.
        void writeRange(u32 image, u32 firstSlot, const glm::mat4* models, u32 count);

        /// Grows every image buffer to hold at least `capacity` slots. Returns true when it grew, which
        /// means the transform descriptor sets must be rebuilt. Only call after waiting for submitted work.
        bool ensureCapacity(u32 capacity);

        /// Moves the current generation to the retired list before growth; submissions that still
        /// reference it keep the buffers alive until the caller retires them.
        void retireCurrent();

        /// Frees every retired generation. Only safe after all slots that referenced them completed.
        void destroyRetired();

        [[nodiscard]] bool hasRetiredGenerations() const noexcept {
            return !m_retired.empty();
        }

        [[nodiscard]] VkBuffer GetBuffer(u32 image) const {
            return m_images[image].buffer->GetBuffer();
        }

        [[nodiscard]] VkDeviceSize GetStride() const noexcept {
            return m_stride;
        }

        [[nodiscard]] u32 GetCapacity() const noexcept {
            return m_capacity;
        }

        [[nodiscard]] u32 GetImageCount() const noexcept {
            return static_cast<u32>(m_images.size());
        }

        /// Diagnostic read-back of a slot translation from the mapped arena. The traditional and the
        /// instanced paths both read these bytes, so a distinct result here proves the data is present
        /// even when the instanced draw does not show it.
        [[nodiscard]] glm::vec3 ReadTranslation(u32 image, u32 slot) const noexcept {
            if (image >= m_images.size() || slot >= m_capacity) return glm::vec3(0.0f);
            const auto* mapped = static_cast<const std::byte*>(m_images[image].buffer->GetMappedPtr());
            glm::mat4 model{1.0f};
            std::memcpy(&model, mapped + m_stride * slot, sizeof(glm::mat4));
            return glm::vec3(model[3]);
        }

    private:
        void allocate(u32 capacity);

        struct ImageStorage {
            std::unique_ptr<Buffer> buffer;
            std::vector<glm::mat4> lastWrites;
            std::vector<bool> written;
        };

        Device* m_vulkanDevice;
        Swapchain* m_vulkanSwapchain;
        u32 m_capacity = 0;
        VkDeviceSize m_stride = 0;
        std::vector<ImageStorage> m_images;
        // Generations replaced by growth; see ensureCapacity/destroyRetired.
        std::vector<std::vector<ImageStorage>> m_retired;
    };
}
