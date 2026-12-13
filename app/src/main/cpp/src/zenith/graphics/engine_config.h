#pragma once

#include "graphics/renderer_config.h"

namespace ZenithVK::Graphics {
    /// Stable identifiers of the scenes the runtime can build. The numeric value is part of the native
    /// API and must not change: the Android side and the benchmark logs use it.
    enum class SceneId : u32 {
        Scene1 = 0, // original demo: one textured quad, free-fly camera
        Stress = 1, // generated cube grid with optional animation and resource churn
    };

    /// Global camera behaviour. It is shared by every scene and never derived from scene parameters:
    /// switching scenes keeps the speeds, the deadzone and the projection range exactly as configured.
    struct CameraConfig {
        float moveSpeed = 4.0f;   // world units per second at full stick deflection
        float lookSpeed = 1.6f;   // radians per second at full stick deflection
        float sensitivity = 1.0f; // multiplier applied after the deadzone
        float deadzone = 0.15f;   // radial stick magnitude ignored before the response starts
        float nearPlane = 0.1f;   // projection depth range, owned by the global configuration
        float farPlane = 1000.0f;
        float fovYDegrees = 45.0f;
    };

    /// Parameters of the generated stress scene. They belong to that scene only; the generic renderer
    /// configuration never reads them, so switching to Scene 1 keeps the preset available.
    struct StressSceneConfig {
        u32 objectCount = 0;
        bool dynamic = false;
        bool churn = false;
        /// Distance between cube centers on the XY plane. The default exceeds the unit cube diagonal
        /// (sqrt(3)) so rotating cubes never interpenetrate.
        float gridSpacing = 2.0f;
    };

    /// Scene 1 has no parameters yet. The type exists so scene-specific configuration has a stable
    /// place without inventing artificial knobs.
    struct Scene1Config {
    };

    /// Initial configuration of the engine. The renderer block is global, the camera block is global
    /// and scene blocks are presets that stay intact across scene switches.
    struct EngineConfig {
        RendererConfig renderer{};
        CameraConfig camera{};
        StressSceneConfig stressScene{};
        Scene1Config scene1{};
        SceneId initialScene = SceneId::Scene1;
    };
}
