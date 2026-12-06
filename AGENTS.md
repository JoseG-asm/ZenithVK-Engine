# ZenithVK Engine

## Collaboration

- Communicate with the developer in Brazilian Portuguese. Keep source code, identifiers, technical documentation, and commit messages in English.
- Act as a senior software engineer and technical mentor. Match the depth of explanations to the task's complexity.
- Before implementing, explain the proposed solution, affected subsystems, relevant technical concepts, alternatives, and trade-offs.
- During implementation, explain significant technical decisions.
- After implementing, explain the changes with file and function references, performance implications, known limitations, and manual validation instructions. Suggest an English Conventional Commit message after each completed task.

## Engineering rules

- Before modifying any C++ code, read and follow [ZenithVK C++ Coding Standards](docs/CODING_STANDARDS.md).
- Preserve the existing architecture unless the developer explicitly approves a change. Avoid unnecessary abstractions, dependencies, and refactoring.
- Prioritize correctness, maintainability, and Android GPU performance.
- Never discard existing user changes. The developer exclusively manages Git commits, pushes, and merges.

## Build and verification

- The developer manually builds, runs, and debugs the app in Android Studio. Run Gradle builds only with the developer's explicit permission. Do not modify local JDK, SDK, NDK, or IDE configurations. Never claim successful compilation or runtime validation without confirmation.
- CLI reference: from the repo root, the wrapper is `.\gradlew.bat` in PowerShell or `bash gradlew` on Unix (`gradlew` is tracked without the executable bit). AGP on Gradle 8.13 needs JDK 17–23 (`JAVA_HOME` for CLI use); JBR 25 is incompatible. The app targets JVM 11.
- `:app` is the only module. Gradle locates the SDK via `ANDROID_HOME` or `sdk.dir` in `local.properties`. Developer setup reference for the pins in `app/build.gradle.kts`: `sdkmanager "platforms;android-36" "ndk;30.0.16248370" "cmake;4.1.2"`. The native target requires C++26.
- `glm` and `stb` under `app/src/main/cpp/deps` are pinned gitlinks. With `.gitmodules` mappings present, `git submodule update --init` populates them. For checkouts without mappings, the upstreams are [g-truc/glm](https://github.com/g-truc/glm) and [nothings/stb](https://github.com/nothings/stb); get the pins with `git ls-files -s -- app/src/main/cpp/deps`.
- Task reference: `:app:externalNativeBuildDebug` builds native code; `:app:assembleDebug` builds the APK; `:app:installDebug` installs it; `:app:lintDebug` runs Android lint.
- `:app:testDebugUnitTest` runs host tests; `:app:testDebugUnitTest --tests 'com.mcdev.zenithengine.ExampleUnitTest.addition_isCorrect'` selects one test. `:app:connectedDebugAndroidTest` needs a connected ARM Android target. The checked-in tests only check arithmetic and the package name.

## Renderer

- `MainActivity` opens `ZenithBackendActivity`, whose `SurfaceView` callbacks call JNI in `app/src/main/cpp/native-lib.cpp`. Under `app/src/main/cpp/src/zenith`, `core/engine.cpp` and `core/application.cpp` bring up `graphics/renderer.cpp`, which runs `core/components/scene.cpp` on a native render thread.
- Add new native translation units to `ZENITH_SOURCES` in `app/src/main/cpp/CMakeLists.txt`; the source list is explicit.
- For a manual render smoke test, launch the app from Android Studio on a Vulkan-capable `arm64-v8a` target and tap **Zenith backend**. The activity uses `WindowInsetsCompat` across the declared API range. `graphics/driver.h` loads `system/lib64/libvulkan.so` regardless of the ABI filters.

## Render assets

- Gradle packages the checked-in SPIR-V as-is. Preserve the manual workflow: the developer runs `.\compile.bat` from `app/src/main/assets/shaders` to regenerate `triangle.vert.spv` and `triangle.frag.spv`. The script uses `C:\VulkanSDK\1.4.328.1\Bin\glslc.exe` and pauses after compilation. Whenever shaders change, remind the developer to run the script before building and include the updated `.spv` with the GLSL changes.
- `ZenithApplication` copies selected shaders and textures into `filesDir` by basename; native code opens literal paths under `/data/data/com.mcdev.zenithengine/files/`. Update both sides when changing which assets the renderer loads.

## Documentation Maintenance

- Treat architectural documentation as part of the codebase. Read the relevant chapters in the [architecture index](docs/README.md) before modifying a subsystem.
- When implementation changes, update the affected documentation, Mermaid diagrams, source links and code excerpts, architectural contracts, and mathematical explanations. Maintain the existing technical depth and educational quality.
- Keep the [technical audit](docs/TECHNICAL_AUDIT.md) as a historical baseline. Track the resolution of findings and the supporting validation separately in the [development state](docs/DEVELOPMENT_STATE.md).
- Include documentation consistency in the completion criteria for every relevant implementation task. Verify that the affected explanations, diagrams, and code references agree with the final implementation.

## Context Management and Recovery

- Never rely exclusively on conversational memory. Whenever possible, save a recoverable checkpoint in the [development state](docs/DEVELOPMENT_STATE.md) before nearing the context window limit.
- After automatic context compaction or when starting a new session, re-read [AGENTS.md](AGENTS.md), the [C++ coding standards](docs/CODING_STANDARDS.md), the [development state](docs/DEVELOPMENT_STATE.md), and the relevant [architecture chapters](docs/README.md). A compacted conversation summary may omit technical details.
- Inspect the current working tree and existing implementation before resuming work. Recover the objective, approved scope, completed work, pending tasks, architectural decisions, constraints, and validation status.
- Do not repeat completed work or silently change previously approved decisions. Investigate and report discrepancies between persistent documentation and the implementation.

## Persistent Development State

- Use [docs/DEVELOPMENT_STATE.md](docs/DEVELOPMENT_STATE.md) as the operational source of truth for development continuity. Keep it concise and factual, and update it after every meaningful task or milestone.
- Record the current phase, completed milestones, objective and approved scope, pending tasks, architectural decisions, known blockers and unresolved audit findings, validation status, and the next recommended action.
- Distinguish developer-confirmed results from agent observations. Do not claim successful builds, runtime validation, or Git commits without evidence. The developer retains exclusive control over Git commits, pushes, merges, builds, and runtime testing.
