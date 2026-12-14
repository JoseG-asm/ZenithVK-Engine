#pragma once

#include "engine.h"
#include "telemetry/telemetry.h"

namespace ZenithVK::Graphics {
    class Renderer;
}

namespace ZenithVK::Core {
    class IApplication {
    public:
        IApplication() = default;
        virtual ~IApplication() = default;

        virtual void onInitRenderer() = 0;
        virtual void onMainLoop() = 0;
        virtual void onCleanup() = 0;
    };

    class Application : public IApplication {
    public:
        Application(ANativeWindow* androidWindow, const std::string& assetDirectory,
                    const Graphics::EngineConfig& config = Graphics::EngineConfig{});
        ~Application() override;

        void onInitRenderer() override;
        void requestSurfaceResize(int width, int height);
        [[nodiscard]] u32 getActiveScene() const;
        /// Copies the last native telemetry snapshot; the renderer remains the only writer.
        [[nodiscard]] Telemetry::TelemetrySnapshot getTelemetrySnapshot() const;
        void onMainLoop() override;
        void onCleanup() override;

        /// Forwards the virtual joystick state to the renderer's camera input.
        void onSticks(float leftX, float leftY, float rightX, float rightY);
        /// Clears the sticks when the Activity loses focus or is paused.
        void resetSticks();

        /// Forwards a scene switch request to the renderer, which applies it between frames.
        void requestScene(u32 sceneId);

    private:
        ANativeWindow* m_androidNativeWindow;
        std::string m_assetDirectory;
        Graphics::EngineConfig m_config;
        std::unique_ptr<Graphics::Renderer> m_renderer;
    };
}
