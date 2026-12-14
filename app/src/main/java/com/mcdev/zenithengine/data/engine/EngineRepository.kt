package com.mcdev.zenithengine.data.engine

import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.flow

/**
 * Polls the engine bridge while a collector is active. The bridge is read through a provider so the
 * repository can outlive one Activity instance: the Activity attaches its bridge on create and drops it
 * on destroy, and a null provider reports an unavailable engine instead of calling stale JNI.
 *
 * The ViewModel exposes the flow through `stateIn(WhileSubscribed)`, so polling stops shortly after the
 * UI stops observing and no work runs while the editor is in the background.
 */
class EngineRepository(
    private val bridgeProvider: () -> EngineBridge?,
    private val pollIntervalMs: Long = DEFAULT_POLL_INTERVAL_MS,
) {
    fun snapshots(): Flow<EngineSnapshot> = flow {
        while (true) {
            emit(bridgeProvider()?.snapshot() ?: EngineSnapshot(available = false))
            delay(pollIntervalMs)
        }
    }.distinctUntilChanged()

    fun requestScene(sceneId: Int) {
        bridgeProvider()?.requestScene(sceneId)
    }

    companion object {
        const val DEFAULT_POLL_INTERVAL_MS = 500L
    }
}
