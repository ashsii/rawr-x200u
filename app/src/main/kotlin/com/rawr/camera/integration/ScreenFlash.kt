package com.rawr.camera.integration

import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.combine
import kotlinx.coroutines.flow.distinctUntilChanged

/** Keep the ticket until the light is switched off or the viewfinder loses foreground. */
internal fun screenLights(enabled: Flow<Boolean>, foreground: CaptureForeground): Flow<ScreenLight?> =
    combine(enabled.distinctUntilChanged(), foreground.tokens) { on, token ->
        token?.takeIf { on }?.let(::ScreenLight)
    }

/** One continuous illumination, acknowledged by the window after drawing the white UI. */
internal class ScreenLight(val foregroundToken: Any) {
    val presentedAtNs = CompletableDeferred<Long>()

    suspend fun awaitSettled(settleMs: Long, clockNs: () -> Long): Long {
        val presented = presentedAtNs.await()
        val remainingNs = presented + settleMs * 1_000_000L - clockNs()
        if (remainingNs > 0) delay((remainingNs + 999_999L) / 1_000_000L)
        return presented
    }
}
