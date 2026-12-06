# ZenithVK Development State

Operational record for resuming development. The [technical audit](TECHNICAL_AUDIT.md) remains the historical baseline; current finding status and validation evidence belong here.

## Current Phase

**Agentic Engineering preparation — closeout pending developer review.** Engine stabilization, component system improvements, performance optimization, and Project Odyssey development follow this phase.

## Current Objective and Approved Scope

Finalize the agent workflow by adding documentation maintenance and context recovery policies to [AGENTS.md](../AGENTS.md) and creating this continuity record. The approved closeout scope is limited to those two files. Builds, runtime testing, and Git commits, pushes, and merges remain under the developer's exclusive control.

## Completed Milestones

- **Developer-confirmed:** Dependency configuration was restored during preparation. The developer reports no engine implementation changes during this phase.
- **Project documentation in place:** The [C++ coding standards](CODING_STANDARDS.md), the [technical audit](TECHNICAL_AUDIT.md) at recorded baseline `92a8d4d24c66936419e4e18dd64301e8b89ac1c7`, and the [As-Is architecture book](README.md) with its index and nine chapters are available.
- **Agent completed for review:** The new workflow policies and this development state record are written.

## Pending Tasks

- Review and close the Agentic Engineering preparation phase.
- Agree on the first engine stabilization task and its validation criteria. Component system work, performance optimization, and Project Odyssey development are outside the current scope.

## Architectural Decisions to Carry Forward

- Preserve the [Android/JNI entry point](architecture/android-lifecycle.md#surface-callbacks), [native renderer lifecycle](architecture/engine-lifecycle-and-ownership.md), Vulkan wrappers, and existing subsystem boundaries unless the developer approves a change. The [active demo uses `Renderable`](architecture/scene-and-components.md#the-active-renderable-path); the [typed entity path](architecture/scene-and-components.md#the-experimental-entity-path) is experimental and does not feed the frame.
- Keep [frame slots, swapchain image indices, and presentation completion](architecture/frame-lifecycle-and-synchronization.md#resource-indexing) distinct. Preserve command buffer reuse and persistent uniform mappings where their lifetime and synchronization contracts are satisfied.
- Preserve the [shader binding interface and manual SPIR-V workflow](architecture/descriptors-and-shaders.md). The checked-in SPIR-V is packaged as-is.

## Known Blockers and Unresolved Audit Findings

No documentation blocker is recorded. No audit finding has a recorded resolution from this phase.

| Area | Status and evidence to carry forward |
| --- | --- |
| First-frame correctness and presentation | **Open.** [Descriptor pool capacity](TECHNICAL_AUDIT.md#1-descriptor-pool-capacity-is-below-the-minimum-scene-requirement), [UBO write ordering](TECHNICAL_AUDIT.md#2-ubo-writes-occur-after-the-submission-that-reads-them), [presentation semaphore reuse](TECHNICAL_AUDIT.md#3-presentation-semaphore-reuse-relies-on-the-wrong-completion-guarantee), and [frame failure recovery](TECHNICAL_AUDIT.md#4-acquire-submit-and-present-lack-failure-propagation-and-recovery) can affect startup or sustained rendering. |
| Other Vulkan correctness | **Open.** [Findings 5–8](TECHNICAL_AUDIT.md#5-vertex-upload-has-no-explicit-dependency-for-vertex-fetch) cover vertex upload visibility, the 1× MSAA resolve path, device negotiation, and surface setup. |
| Scene and components | **Open.** [Findings 9–13](TECHNICAL_AUDIT.md#4-entities-objects-and-scene-scalability) cover the disconnected entity path, component inputs and ownership, descriptor aliasing, and invalidation during scene changes. |
| Android lifecycle, memory, and assets | **Open.** [Audit section 5](TECHNICAL_AUDIT.md#5-android-lifecycle-memory-and-assets) covers surface ownership, main-thread waits, metrics, partial cleanup, and asset loading. |
| Performance and technical debt | **Pending measurement or follow-up.** See [mobile GPU hypotheses](TECHNICAL_AUDIT.md#6-mobile-gpu-performance-static-facts-and-hypotheses) and [technical debt](TECHNICAL_AUDIT.md#7-technical-debt-and-architectural-direction). |

## Validation Status

- **Agent observations:** The current `.gitmodules` contains mappings for `glm` and `stb`. The architecture book received static verification against the source, including its 29 Mermaid diagrams, source excerpts, links, and worked projection example.
- **Validation limits:** This closeout used documentation checks only. No developer-confirmed Android Studio build, device run, GPU profile, or Git commit is recorded for it. Packaged SPIR-V correspondence with GLSL remains unverified.

## Next Recommended Action

Review the two closeout documents. After accepting them, agree on a bounded stabilization task with the developer, starting with the [descriptor pool capacity finding](TECHNICAL_AUDIT.md#1-descriptor-pool-capacity-is-below-the-minimum-scene-requirement).
