# ZenithVK Engine

## Collaboration

- Communicate in Brazilian Portuguese; keep code, identifiers, technical docs and commits in English.
- Keep every file UTF-8 without BOM. UI strings stay pure ASCII and use Material vector icons instead of improvised Unicode glyphs; a scan for characters outside ASCII is part of the static checklist for Kotlin and resources.
- Act as a senior engineer and mentor. Before implementation, briefly explain the approach, affected subsystems, concepts and relevant trade-offs. During work, report significant decisions only. At each milestone, summarize changes with file/function references, rationale, performance implications, limitations, verification and manual tests, and state the English Conventional Commit message for the batch.
- Scale explanations to complexity. Explain nontrivial code and Vulkan contracts; avoid repeating plans, findings or summaries.

## Engineering

- Follow [C++ standards](docs/CODING_STANDARDS.md) before editing C++ and [Kotlin/Compose standards](docs/KOTLIN_CODING_STANDARDS.md) before editing any Kotlin or Compose file; read relevant sections of [architecture docs](docs/README.md) before changing a subsystem.
- Prioritize correctness, maintainability and Android GPU performance. Preserve architecture, ownership and approved contracts; avoid unnecessary abstractions, dependencies, refactors and unrelated edits.
- Preserve frame-slot/image/presentation distinctions, resource lifetimes and valid command-buffer reuse. Investigate regressions using comparable measurements; distinguish hypotheses from evidence. Do not silently lower graphics quality or weaken synchronization.
- Work autonomously within approved scope. Request approval for major architecture or compatibility changes; stop at blockers or required developer validation. Never discard user changes.

## Context and token efficiency

- At session start or after compaction, recover scope and progress from this file, [DEVELOPMENT_STATE.md](docs/DEVELOPMENT_STATE.md), `git status --short`, relevant diffs and applicable standards/docs. Verify against code; investigate discrepancies. Resume pending work, not the original task.
- Search narrowly (`git grep`, `rg`, targeted paths); read relevant ranges and call sites instead of dumping whole files, logs, generated outputs or the full repository. Expand only as dependencies or correctness require.
- Reuse results already in context. Do not reread unchanged material, rerun completed checks without cause, repeat audits or enumerate unrelated files. Batch related reads/searches when practical; bound verbose output while preserving errors and exit status.
- Keep diffs focused; avoid repository-wide formatting/EOL churn and repeated full-tree verification. Verify affected code and widen checks when justified. Never trade correctness or necessary validation for token savings.
- Keep concise checkpoints in DEVELOPMENT_STATE before context exhaustion and after meaningful tasks/milestones: phase, scope, completed/pending work, decisions, blockers, unresolved findings, verification status and next action. Separate agent findings from developer-confirmed results.

## Build and repository workflow

- Developer owns builds, runtime tests and shader compilation. Run Gradle only with explicit permission. Never change local JDK/SDK/NDK/IDE settings or claim unverified build/runtime success. Git commits are performed by the agent under the policy in [Versioning and commits](#versioning-and-commits); pushing, merging, rebasing, resetting or any destructive operation requires explicit authorization.
- `:app` is the only module; C++26; use `app/build.gradle.kts` for toolchain pins and build flags. Gradle 8.13 requires a compatible JDK (17–23; JBR 25 incompatible); JVM target 11. SDK via `ANDROID_HOME` or `local.properties` (`sdk.dir`). Wrapper: `.\gradlew.bat` (PowerShell), `bash gradlew` (Unix).
- Tasks: `:app:compileDebugKotlin`, `:app:externalNativeBuildDebug`, `:app:assembleDebug`, `:app:installDebug`, `:app:lintDebug`, `:app:testDebugUnitTest`, `:app:connectedDebugAndroidTest`. Existing sample tests do not validate renderer correctness. After any Kotlin or Compose change, `.\gradlew.bat :app:compileDebugKotlin` (or `bash gradlew :app:compileDebugKotlin`) is mandatory before delivery; the agent may run only that task. It needs a JDK 17-23 on `JAVA_HOME` or `PATH`; never change the configured toolchain, SDK, NDK or dependencies to make it run.
- Pinned GLM/stb submodules in `app/src/main/cpp/deps`: `git submodule update --init`; inspect `.gitmodules` and `git ls-files -s` for URLs/pins. Add new native units to `ZENITH_SOURCES` in `app/src/main/cpp/CMakeLists.txt`.
- Renderer entry: `MainActivity` → `ZenithBackendActivity`/SurfaceView → `native-lib.cpp` → Engine/Application → Renderer → Scene (native render thread). Smoke test on Vulkan-capable arm64-v8a: launch in Android Studio, tap **Zenith backend**.
- Gradle packages checked-in SPIR-V. For GLSL changes, remind developer to run `.\compile.bat` in `app/src/main/assets/shaders` and include regenerated `.spv`. Keep Android asset extraction and native loading in sync.

## Versioning and commits

- Every implementation, fix, refactor or documentation prompt authorizes the corresponding commits and their push to `origin/development`. Do not request a per-task authorization for commit or push.
- Close each task with this workflow: review the changes; run the checks and compilations previously authorized; fix any failure; inspect `git status --short`, `git diff` and `git diff --cached` and stage only the files and hunks that belong to the task; create one or more atomic commits with English Conventional Commit messages; push to `origin/development`; confirm the local and remote branches are synchronized; report the commit hashes and the push result.
- Never accumulate finished work only in the local repository, and never create one commit per touched file: a commit is a coherent unit of work, and inseparable hunks stay together.
- Inspect the diff before every commit and keep unrelated pre-existing changes out of the stage. Never discard or restore the developer's work, and never use `git add .`.
- Never version personal configuration, credentials or machine-specific files: `local.properties`, `.opencode/`, `opencode.json`, `package.json`, absolute SDK paths in scripts, or local tool toggles in `gradle.properties`. Preserve them in the working tree.
- Do not publish code with compilation errors or known regressions, and never claim a verification that was not actually executed. When manual on-device validation is indispensable, wait for the developer's confirmation before publishing; purely investigative tasks with no changes need no commit.
- Builds, device tests and shader compilation remain the developer's responsibility. Include regenerated SPIR-V artifacts in the same commit as the GLSL that produced them.
- If the remote diverged, stop the publication and report the problem. Never force-push. Merge, rebase, branch creation or deletion, `main` integrations and Pull Requests still require explicit authorization.

## Branching and integration

- The repository has two permanent branches: `main` is the stable, integrated, validated version; `development` is the active development line for every engine subsystem.
- All day-to-day work happens on `development`. Do not create separate branches per feature, fix or subsystem.
- Keep commits atomic with Conventional Commit messages in English.
- After the initial consolidation, `main` receives changes only through approved Pull Requests.
- Integrate Pull Requests with merge commits so every individual commit is preserved.
- Synchronize `development` with `main` after every integration.
- Temporary branches are allowed only for high-risk experiments and require explicit authorization.
- Publication to `origin/development` is automatic under the commit policy above. Do not request a second authorization only for the push, and never accumulate finished commits only in the local repository.
- Push only `development`; integrating it into `main` happens exclusively through an approved Pull Request.
- Merge, rebase and branch deletion require explicit authorization. Never force-push.
- Historical branches remain until cleanup is explicitly authorized.

## Documentation

- Update only affected architecture chapters, diagrams, links, code excerpts, contracts and math; retain technical depth and verify consistency with implementation.
- Keep [TECHNICAL_AUDIT.md](docs/TECHNICAL_AUDIT.md) historical; track resolutions and evidence in DEVELOPMENT_STATE. Treat documentation consistency as part of task completion.

## Android architecture

- The Android layer is Kotlin + Jetpack Compose + Material 3 with the ZenithVK design tokens. XML layouts, ViewBinding, AppCompat, Material 2 views and legacy themes are retired; do not reintroduce them without explicit authorization.
- Activities extend `ComponentActivity`. `ZenithBackendActivity` owns the `SurfaceView`, the `VirtualJoysticksView`, the JNI symbols and the native engine lifecycle; Compose only places the surface host.
- The UI follows MVVM with unidirectional data flow: immutable `EditorUiState`, sealed `EditorAction`, and one reducer per ViewModel. ViewModels live in `com.mcdev.zenithengine.viewmodel`, expose `StateFlow`, and are observed with lifecycle-aware collection (`collectAsStateWithLifecycle`). Screens never call JNI directly.
- Layers are separated: `ui` (components, theme, screens), `viewmodel` (state and intents), `data/engine` (`EngineBridge`, `EngineRepository`, `EngineSnapshot`), and the native backend, which remains the source of truth for rendering state.
- JNI access is main-thread serialized and guarded by an explicit bridge with attach/detach ownership; do not rely on Kotlin `try/catch` as a lifetime guarantee. Read [Kotlin/Compose standards](docs/KOTLIN_CODING_STANDARDS.md) and [the runtime editor architecture](docs/RUNTIME_EDITOR.md) before touching this layer.
