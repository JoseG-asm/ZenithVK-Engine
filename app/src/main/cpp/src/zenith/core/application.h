#pragma once

#include "engine.h"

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
        Application(ANativeWindow* androidWindow, const std::string& assetDirectory);
        ~Application() override;

        void onInitRenderer() override;
        void onMainLoop() override;
        void onCleanup() override;

    private:
        ANativeWindow* m_androidNativeWindow;
        std::string m_assetDirectory;
        std::unique_ptr<Graphics::Renderer> m_renderer;
    };
}
