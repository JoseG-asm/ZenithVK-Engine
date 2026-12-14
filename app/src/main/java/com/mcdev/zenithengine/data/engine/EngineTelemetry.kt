package com.mcdev.zenithengine.data.engine

/**
 * Typed transport model for the native telemetry snapshot.
 *
 * The native side constructs these immutable Kotlin objects from a copied [TelemetrySnapshot] in one
 * JNI call per collection cycle; it never exposes the C++ structure or a raw binary layout. Optional
 * sections and individual metric availability are explicit, so a valid zero is never confused with
 * missing information. All values are read-only after construction and safe to retain across
 * recomposition and configuration changes.
 */
data class EngineTelemetry(
    val schemaVersion: Int,
    val sequence: Long,
    val lifecycle: TelemetryLifecycle,
    val scene: SceneTelemetry,
    val cumulative: CumulativeTelemetry,
    val timing: TimingTelemetry,
    val frame: FrameTelemetry?,
    val surface: SurfaceTelemetry?,
    val graphics: GraphicsTelemetry?,
    val memory: MemoryTelemetry?,
    val vulkan: VulkanTelemetry?,
) {
    /** Called by JNI with the native lifecycle code; the public constructor takes the typed enum. */
    constructor(
        schemaVersion: Int,
        sequence: Long,
        lifecycleCode: Int,
        scene: SceneTelemetry,
        cumulative: CumulativeTelemetry,
        timing: TimingTelemetry,
        frame: FrameTelemetry?,
        surface: SurfaceTelemetry?,
        graphics: GraphicsTelemetry?,
        memory: MemoryTelemetry?,
        vulkan: VulkanTelemetry?,
    ) : this(
        schemaVersion = schemaVersion,
        sequence = sequence,
        lifecycle = TelemetryLifecycle.fromWire(lifecycleCode),
        scene = scene,
        cumulative = cumulative,
        timing = timing,
        frame = frame,
        surface = surface,
        graphics = graphics,
        memory = memory,
        vulkan = vulkan,
    )
}

enum class TelemetryLifecycle {
    STARTING,
    RUNNING,
    STOPPING,
    STOPPED,
    FAILED,
    UNKNOWN;

    companion object {
        fun fromWire(value: Int): TelemetryLifecycle = when (value) {
            0 -> STARTING
            1 -> RUNNING
            2 -> STOPPING
            3 -> STOPPED
            4 -> FAILED
            else -> UNKNOWN
        }
    }
}

/** Four-state capability result shared with the native [FeatureState]. Unknown is never Enabled. */
enum class VulkanFeatureState {
    UNKNOWN,
    UNSUPPORTED,
    DISABLED,
    ENABLED;

    companion object {
        fun fromWire(value: Int): VulkanFeatureState = when (value) {
            1 -> UNSUPPORTED
            2 -> DISABLED
            3 -> ENABLED
            else -> UNKNOWN
        }
    }
}

enum class PrimitiveTopology {
    UNKNOWN,
    TRIANGLE_LIST,
    TRIANGLE_STRIP,
    TRIANGLE_FAN,
    OTHER;

    companion object {
        fun fromWire(value: Int): PrimitiveTopology = when (value) {
            1 -> TRIANGLE_LIST
            2 -> TRIANGLE_STRIP
            3 -> TRIANGLE_FAN
            4 -> OTHER
            else -> UNKNOWN
        }
    }
}

/** One optional scalar. [available] is false when the native source has no trustworthy value. */
data class TelemetryMetricDouble(
    val value: Double,
    val available: Boolean,
)

data class SceneTelemetry(
    val activeSceneId: Int,
    val stressObjects: Int,
    val stressDynamic: Boolean,
    val stressChurn: Boolean,
    val instancingRequested: Boolean,
)

data class CumulativeTelemetry(
    val presentedFrames: Long,
    val failedFrames: Long,
    val swapchainRecreations: Long,
    val sceneSwitches: Long,
    val sceneSwitchFailures: Long,
    val sceneSwitchRejections: Long,
)

data class TimingTelemetry(
    val uptimeSeconds: TelemetryMetricDouble,
    val fps: TelemetryMetricDouble,
    val frameIntervalMs: TelemetryMetricDouble,
    val averageFrameIntervalMs: TelemetryMetricDouble,
    val gpuFrameMs: TelemetryMetricDouble,
)

data class FrameTelemetry(
    val objects: Int,
    val draws: Int,
    val instances: Int,
    val groups: Int,
    val triangles: Int,
    val descriptorBinds: Int,
    val bufferBinds: Int,
    val recordings: Int,
    val uploads: Int,
    val churnCreated: Int,
    val churnRetired: Int,
    val prepareMs: Double,
    val uploadWaitMs: Double,
    val recordMs: Double,
    val topology: PrimitiveTopology,
    val cacheHit: Boolean,
) {
    /** JNI passes the topology code so it does not need to construct Kotlin enum objects. */
    constructor(
        objects: Int,
        draws: Int,
        instances: Int,
        groups: Int,
        triangles: Int,
        descriptorBinds: Int,
        bufferBinds: Int,
        recordings: Int,
        uploads: Int,
        churnCreated: Int,
        churnRetired: Int,
        prepareMs: Double,
        uploadWaitMs: Double,
        recordMs: Double,
        topologyCode: Int,
        cacheHit: Boolean,
    ) : this(
        objects = objects,
        draws = draws,
        instances = instances,
        groups = groups,
        triangles = triangles,
        descriptorBinds = descriptorBinds,
        bufferBinds = bufferBinds,
        recordings = recordings,
        uploads = uploads,
        churnCreated = churnCreated,
        churnRetired = churnRetired,
        prepareMs = prepareMs,
        uploadWaitMs = uploadWaitMs,
        recordMs = recordMs,
        topology = PrimitiveTopology.fromWire(topologyCode),
        cacheHit = cacheHit,
    )
}

data class SurfaceTelemetry(
    val format: Int,
    val colorSpace: Int,
    val extentWidth: Int,
    val extentHeight: Int,
    val displayWidth: Int,
    val displayHeight: Int,
    val preTransform: Int,
    val compositeAlpha: Int,
    val imageCount: Int,
)

data class GraphicsTelemetry(
    val requestedPresentMode: Int,
    val requestedSwapchainImages: Int,
    val requestedMaxSamples: Int,
    val requestedSampleShading: Boolean,
    val requestedAnisotropicFiltering: Boolean,
    val requestedMaxAnisotropy: Float,
    val requestedFramesInFlight: Int,
    val requestedMaxPresentsInFlight: Int,
    val requestedInstancing: Boolean,
    val presentMode: Int,
    val swapchainImages: Int,
    val samples: Int,
    val sampleShading: Boolean,
    val anisotropicFiltering: Boolean,
    val maxAnisotropy: Float,
    val framesInFlight: Int,
    val maxPresentsInFlight: Int,
    val pipelineTopology: Int,
)

data class MemoryHeapTelemetry(
    val usage: Long,
    val budget: Long,
    val flags: Int,
)

data class MemoryTelemetry(
    val heapCount: Int,
    val totalUsage: Long,
    val totalBudget: Long,
    val heaps: List<MemoryHeapTelemetry>,
) {
    /** JNI passes primitive arrays; the public model keeps only an immutable list of heaps. */
    constructor(
        heapCount: Int,
        totalUsage: Long,
        totalBudget: Long,
        heapUsage: LongArray,
        heapBudget: LongArray,
        heapFlags: IntArray,
    ) : this(
        heapCount = heapCount,
        totalUsage = totalUsage,
        totalBudget = totalBudget,
        heaps = buildList {
            val count = minOf(heapCount, heapUsage.size, heapBudget.size, heapFlags.size)
            repeat(count) { index ->
                add(
                    MemoryHeapTelemetry(
                        usage = heapUsage[index],
                        budget = heapBudget[index],
                        flags = heapFlags[index],
                    ),
                )
            }
        },
    )
}

data class VulkanExtensionsTelemetry(
    val surfaceMaintenanceKHR: Boolean,
    val surfaceMaintenanceEXT: Boolean,
    val properties2Extension: Boolean,
)

data class VulkanValidationTelemetry(
    val requested: Boolean,
    val layerAvailable: Boolean,
    val layerEnabled: Boolean,
    val debugMessengerActive: Boolean,
    val synchronizationValidationEnabled: Boolean,
)

data class VulkanFeaturesTelemetry(
    val timelineSemaphores: VulkanFeatureState,
    val presentWait: VulkanFeatureState,
    val presentFences: VulkanFeatureState,
    val memoryBudget: VulkanFeatureState,
    val synchronization2: VulkanFeatureState,
    val sampleRateShading: VulkanFeatureState,
    val samplerAnisotropy: VulkanFeatureState,
    val gpuTiming: VulkanFeatureState,
) {
    /** JNI passes state codes so it does not need to construct Kotlin enum objects. */
    constructor(
        timelineSemaphores: Int,
        presentWait: Int,
        presentFences: Int,
        memoryBudget: Int,
        synchronization2: Int,
        sampleRateShading: Int,
        samplerAnisotropy: Int,
        gpuTiming: Int,
    ) : this(
        timelineSemaphores = VulkanFeatureState.fromWire(timelineSemaphores),
        presentWait = VulkanFeatureState.fromWire(presentWait),
        presentFences = VulkanFeatureState.fromWire(presentFences),
        memoryBudget = VulkanFeatureState.fromWire(memoryBudget),
        synchronization2 = VulkanFeatureState.fromWire(synchronization2),
        sampleRateShading = VulkanFeatureState.fromWire(sampleRateShading),
        samplerAnisotropy = VulkanFeatureState.fromWire(samplerAnisotropy),
        gpuTiming = VulkanFeatureState.fromWire(gpuTiming),
    )
}

data class VulkanTelemetry(
    val apiVersion: Int,
    val deviceApiVersion: Int,
    val vendorId: Int,
    val deviceId: Int,
    val deviceType: Int,
    val timestampValidBits: Int,
    val timestampPeriod: Float,
    val deviceName: String,
    val extensions: VulkanExtensionsTelemetry,
    val validation: VulkanValidationTelemetry,
    val features: VulkanFeaturesTelemetry,
)
