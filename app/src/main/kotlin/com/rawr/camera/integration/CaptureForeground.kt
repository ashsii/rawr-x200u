package com.rawr.camera.integration

import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow

/**
 * Local camera-request admission identity. Pause/stop invalidates every pending request immediately;
 * resume issues a new identity. It is not location authorization and never waits for location work.
 */
class CaptureForeground(private val onChanged: (Boolean) -> Unit = {}) {
    private class Token(val owner: Any)
    private val current = MutableStateFlow<Token?>(null)
    internal val tokens: StateFlow<Any?> = current.asStateFlow()

    fun token(): Any? = current.value

    fun resume(owner: Any) {
        current.value = Token(owner)
        onChanged(true)
    }

    /** A late pause from a replaced owner leaves the newer identity intact. */
    fun pause(owner: Any) {
        val token = current.value ?: return
        if (token.owner === owner && current.compareAndSet(token, null)) onChanged(false)
    }
}
