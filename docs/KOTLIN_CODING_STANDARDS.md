# ZenithVK — Kotlin and Jetpack Compose Coding Standards

These rules are mandatory for the Android presentation layer. The native C++ engine remains the
authoritative source of engine state; Kotlin observes and requests, never duplicates or mutates it.

## Language and compatibility

- Kotlin 2.0.21 with the Compose compiler plugin of the same version, Compose BOM 2024.09.00, AndroidX
  AppCompat/Activity, Material3, `material-icons-core` and `ui-tooling` in debug builds. These are the
  versions resolved by the current Gradle toolchain; do not assume newer APIs.
- Follow the official Kotlin naming conventions: `UpperCamelCase` for types and composables,
  `lowerCamelCase` for functions/properties, `UPPER_SNAKE_CASE` for compile-time constants.
- Prefer val and immutable data. Kotlin null-safety is part of the contract: no `!!` on values that can
  arrive from JNI, lifecycle callbacks or layout results; model absence explicitly (`null`, sealed
  types) and render it as N/A, never as invented data.
- Use explicit imports. Wildcard imports are limited to `androidx.compose.runtime.*` and
  `androidx.compose.foundation.layout.*`; anything else must name its symbol so unresolved references
  and name collisions are visible during review.
- Extension functions from Compose (`Modifier.fillMaxSize`, `Canvas.nativeCanvas`,
  `WindowInsets.safeDrawing`, …) require their own import. A missing import surfaces as
  “unresolved reference” or “cannot infer type”, not as a layout bug.
- Do not mix Android views APIs and Compose APIs without an explicit interop boundary: Android view
  state lives in the Activity/host, Compose state lives in composables, and `AndroidView` is the only
  bridge.
- Never reference APIs that are absent from the resolved dependencies (for example `Icons.Filled.Pause`
  from `material-icons-extended`, which is not a dependency). Draw small icons with `Canvas` instead.
- Do not add dependencies, Gradle plugins, compiler flags or toolchain versions without developer
  authorization and a build validation.

## Compose contracts

- State hoisting: leaf composables receive values and lambdas; the screen owns the state. No composable
  reads engine state directly except through the provided provider lambdas.
- `remember` for ephemeral UI state, `rememberSaveable` only for state that must survive process
  recreation (and only when the type is savable), `derivedStateOf` when the derived value is read more
  often than its inputs change. Never mutate state during composition without a guard; the responsive
  layout initialises its sizes from zero once and then keeps them.
- `LaunchedEffect` for polling and suspend work keyed to stable inputs; `DisposableEffect` for
  registering and removing listeners; `SideEffect` only to publish values to non-Compose owners. Effects
  never start engine work silently.
- Composables are free of side effects: no JNI calls per recomposition except the throttled polling loop
  (2 Hz here). Batch reads, avoid allocations in draw lambdas, and keep `Canvas` work proportional.
- Preserve component identity across recompositions: stable keys in lists, the same `SurfaceView`
  instance hosted by a single `FrameLayout`, and `AndroidView(factory = …)` returning an already-created
  view only once.
- Capture constraints explicitly before entering nested scopes:
  `val availableWidth = maxWidth` immediately inside `BoxWithConstraints`, then use the local inside
  rows, columns, nested lambdas and local helper functions. Never rely on an implicit
  `BoxWithConstraintsScope` receiver across a lambda boundary.
- Respect receivers and DSL markers: `weight` only in `RowScope`/`ColumnScope`, `align` only in
  `BoxScope`, `Modifier` extensions must be applied on the correct scope. Verify that a helper used in a
  nested scope is either a plain function or declared on that scope.
- Use `Modifier` parameter first with a default for every reusable composable; never chain unrelated
  behaviour into a single modifier.

## Rendering and interoperability

- Compose `Canvas` exposes a `DrawScope`. Android `Canvas`/`Paint` are reached through
  `drawContext.canvas.nativeCanvas` and require `import androidx.compose.ui.graphics.nativeCanvas`.
  Text drawn with `android.graphics.Paint` must set `isAntiAlias`, colour, text size in **pixels** and a
  text alignment; `Paint.Align.CENTER` draws around the given x.
- Convert units explicitly: `dp` for layout, `sp` for text, pixels only inside `DrawScope` or
  `android.graphics.Paint`. Use `LocalDensity` for conversions and never hardcode density factors.
- Ownership: the Activity owns the `SurfaceView`, its holder callbacks and the `VirtualJoysticksView`;
  Compose only positions them through `AndroidView`. The engine is created on the first non-zero
  surface, resized through `requestSurfaceResize`, and destroyed only by `surfaceDestroyed`. Never
  recreate the engine because of a recomposition or a layout change.
- Threading: UI events reach C++ through JNI entry points that only store atomic state; processing
  happens on the render thread at frame boundaries. Never call Vulkan or engine state from the UI
  thread, and never read non-atomic C++ state from Kotlin.
- The native backend is the source of truth. The editor polls one consolidated `getTelemetry()`
  snapshot per collection cycle; it never calls per-field getters or touches Vulkan state. The
  returned typed model distinguishes unavailable sections and metrics from valid zeros. Do not
  fabricate metrics to fill the layout.
- Spatial convention: the engine is Z-up; gizmos, axes and any spatial control must respect it. The Compose orientation gizmo was removed; the definitive widget belongs to the Vulkan renderer and must use the real camera orientation instead of a static placeholder.

## UI architecture

- Layers: `ui/editor/EditorScreen.kt` (screen composition and layout), `design/EditorDesign.kt`
  (tokens, chrome), `state/…` (UI state and telemetry formatting), `bridge/…` (JNI facade), and
  `components/…` (reusable panels). Keep the native bridge thin and the design system authoritative.
- Centralise colours, spacing, corner radii and typography in the design tokens. Components must not
  hardcode values that already exist there.
- Safe area is mandatory: the editor root applies `WindowInsets.safeDrawing`; overlays are clipped to
  their container; panels never overlap the system bars or cutouts.
- Gestures: one pointer owner per stick, capture only when the touch starts inside the stick's visual
  area, keep tracking the captured pointer anywhere until release/cancel, and reset on pause and focus
  loss. Screens overlays must not intercept panel, divider or menu input.
- Every visible control has an honest state: implemented, disabled/pending, or N/A. Never present
  placeholder text as live telemetry, and never offer a fake runtime toggle (for example a release
  switch that only changes a label).
- Avoid monolithic files: when a composable file exceeds roughly 500 lines or mixes three or more
  responsibilities, split it by responsibility in the same commit.

## Static verification checklist (before delivery)

1. Imports and symbol resolution: every type, extension and icon exists in the resolved dependencies.
2. API signatures and availability for the versions above.
3. Types, nullability and receivers; no implicit-scope access across lambdas.
4. Compose scopes, modifiers and extension functions used in the correct receiver.
5. Lifecycle, recomposition and state ownership; no per-frame JNI or allocation in composition.
6. JNI interop: signatures match the C++ exports and stay on their thread contract.
7. Static checks available without changing the toolchain (import/type inspection, `git diff --check`,
   repository range/link scripts). Kotlin is not compiled by the agent unless a build is authorized.
8. State explicitly that the check was inspection-only; device/build validation belongs to the
   developer.

## Static analysis tools (evaluated, not installed)

- **Android Lint**: Gradle-integrated, knows Android/Compose lifecycle and resources; best signal for
  API misuse, but requires a Gradle run and slows CI.
- **Detekt**: Kotlin-specific complexity, style and potential-bug rules; highly configurable, needs
  setup and a baseline to avoid noise.
- **Ktlint**: formatting and import ordering; cheap and deterministic, but formatting-only and can
  conflict with IDE conventions.
- None is installed or configured in this batch. Adding them requires developer authorization and a
  build/CI validation; until then the manual checklist above is the contract.
## MVVM and unidirectional data flow

The editor uses MVVM with a single unidirectional flow. A composable renders state and forwards intent; it never calls JNI, mutates domain state, or owns data that must survive recomposition.

- **Data layer** (`data/engine`): `EngineSnapshot` is an immutable telemetry sample, `EngineBridge` owns the lambdas that call the Activity's JNI symbols (it never holds the Activity), and `EngineRepository` polls the bridge as a `Flow` and forwards scene requests. Every bridge call is guarded so a teardown race degrades to `available = false` instead of throwing into the UI thread.
- **State** (`ui/editor/EditorUiState`): one immutable data class for structural editor state plus the latest telemetry. Widths and drag previews stay in the composable because they depend on constraints.
- **Intent** (`ui/editor/EditorAction`): a sealed interface. The ViewModel is the only reducer.
- **ViewModel** (`ui/editor/EditorViewModel`): exposes `StateFlow<EditorUiState>` built by combining structural state with the telemetry flow through `stateIn(SharingStarted.WhileSubscribed(...))`, so polling stops shortly after the composition stops observing. The Activity attaches its bridge in `onCreate` and detaches it in `onDestroy`, so a retained ViewModel never references a destroyed Activity.
- **Composition**: `collectAsStateWithLifecycle()` reads the state; `dispatch(action)` sends intent. Collections are `collectAsStateWithLifecycle` or `collectAsState`, never blocking reads.
- **Lifecycle**: screens extend `ComponentActivity` when they host Compose. AppCompat remains only where a legacy screen still needs it and is not a dependency of the editor path.

### Dependency policy

Compose artifacts come from the Compose BOM. Lifecycle artifacts (`lifecycle-viewmodel-compose`, `lifecycle-runtime-compose`) are declared in `gradle/libs.versions.toml` under one `lifecycle` version aligned with the resolved Lifecycle version; do not hardcode versions in `app/build.gradle.kts`.
## Definite package layout

```
com.mcdev.zenithengine
├── data/engine/          EngineBridge, EngineRepository, EngineSnapshot, SceneIds
├── viewmodel/            EditorViewModel (the only ViewModel for the editor)
├── ui/activities/        ZenithBackendActivity (surface + JNI + native ownership)
├── ui/main/              MainActivity (Compose launcher)
├── ui/editor/            EditorScreen, EditorUiState, EditorAction, EditorTelemetry
├── ui/editor/components/ Toolbar, Hierarchy, Inspector, Viewport, Diagnostics, StatusBar, menus, dividers
├── ui/editor/diagnostics/ StatsTab, DiagnosticCard, EmptyTelemetryTab
├── ui/theme/             Colors, Dimensions, Typography, EditorTheme (tokens + primitives)
└── ui/views/             VirtualJoysticksView (native overlay)
```

Every ViewModel lives in `viewmodel`. A ViewModel that holds no state or behaviour must be deleted, not kept as a placeholder. Do not merge unrelated responsibilities only to reduce the file count.

### ViewModel responsibilities

- Own structural state and reduce intents. Expose exactly one `StateFlow<UiState>` for the screen.
- Combine telemetry as a separate flow; use `SharingStarted.WhileSubscribed` so polling stops when no lifecycle-aware collector exists.
- Never hold an Activity, a `View`, or a JNI bridge beyond its owner's lifetime. The Activity attaches the bridge in `onCreate` and detaches it in `onDestroy`.
- Never call JNI from a composable or from the data layer directly; route through `EngineBridge`.

### Interoperability safety

- The native renderer is the source of truth. Kotlin keeps no duplicate rendering state.
- All JNI entry points are main-thread serialized; the bridge's `available` check is ordering protection, not a substitute for it. Kotlin `try/catch` is defensive only.
- The SurfaceView identity is preserved for the whole Activity lifetime; Compose places the host view instead of recreating the surface.
- If a lifetime hazard requires a native change, document the cause and proposed fix before touching the renderer.
### Direct dependencies and classpath audits

- Declare every API the code uses directly. Do not rely on a library arriving transitively through Compose, Lifecycle or another artifact: if `activity-compose`, `activity-ktx`, a lifecycle delegate or any other symbol is referenced, add it to `gradle/libs.versions.toml` and to `app/build.gradle.kts`.
- The Compose BOM manages only Compose artifacts. Activity, Lifecycle and other AndroidX groups need explicit versions in the catalog; keep them compatible with the versions that Gradle actually resolves.
- Removing a dependency is a classpath change: grep the whole `app/src` tree for the APIs it provided (`AppCompatActivity`, `setContent`, `viewModels`, `OnBackPressedCallback`, `enableEdgeToEdge`, Material views, ViewBinding, Navigation) before deleting the entry. A build must confirm the result.
- After moving or extracting composables between files or packages, verify three things explicitly: the `package` declaration, the imports of every cross-file symbol, and the visibility of shared helpers. Private helpers stay file-scoped only while a single file uses them; a widget used from another file must be public (or internal by deliberate choice) and live in the right package. Shared dimensions and colors belong to `ui/theme`, never to a screen file.
- The pre-delivery checklist includes a compilation of the affected variant; static inspection alone cannot prove imports, visibility or resource references.
- `:app:compileDebugKotlin` is mandatory after every Kotlin or Compose change and is the only Gradle task the agent runs. Use `.\gradlew.bat :app:compileDebugKotlin` (Windows) or `bash gradlew :app:compileDebugKotlin`; a conforming earlier build is not evidence for a new edit because the compiler catches artifact-level defects (stray quoting from edit scripts, unresolved `dp` imports, deprecations) that static scans miss. The task requires a JDK 17-23; report the concrete blocker instead of editing the toolchain when none is available.
## Encoding and text

- Every source, resource and documentation file is UTF-8 **without BOM**. Tools that read files with a non-UTF-8 console codepage corrupt non-ASCII bytes on the way through; prefer tools that preserve bytes and verify with a scan instead of copying displayed text.
- UI strings are pure ASCII. Use Material vector icons or small Canvas drawings for symbols instead of improvised Unicode glyphs (arrows, bullets, check marks, tree characters); separators are `|` or a spacing.
- A text scan for characters outside `\u0000-\u007F` is part of the pre-delivery checklist for `.kt`, `res/**` and screenshots-driven strings. Legitimate prose may use punctuation in docs, but never the replacement character U+FFFD or the classic mojibake sequences `Ã`, `â€”`, `Â`.
- Do not fix a corrupted string by re-typing it from console output. Inspect the bytes, rewrite the line from its intended content, and re-run the scan.
