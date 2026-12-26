package com.rawr.camera.integration

import kotlin.test.Test
import kotlin.test.assertEquals
import kotlin.test.assertNotNull
import kotlin.test.assertNotSame
import kotlin.test.assertNull
import kotlin.test.assertSame
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.async
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.stateIn
import kotlinx.coroutines.test.advanceTimeBy
import kotlinx.coroutines.test.runCurrent
import kotlinx.coroutines.test.runTest

@OptIn(ExperimentalCoroutinesApi::class)
class ScreenFlashTest {
    @Test fun lightFollowsTheForegroundSettingNotCaptureActivity() = runTest {
        val foreground = CaptureForeground()
        val viewfinder = Any()
        val state = MutableStateFlow(true to false) // Screen flash enabled, not recording.
        val light = screenLights(state.map { it.first }, foreground)
            .stateIn(backgroundScope, SharingStarted.Eagerly, null)
        runCurrent()
        assertNull(light.value)
        foreground.resume(viewfinder)
        runCurrent()
        val before = assertNotNull(light.value)
        state.value = true to true
        runCurrent()
        assertSame(before, light.value)
        state.value = true to false
        runCurrent()
        assertSame(before, light.value)
        state.value = false to false
        runCurrent()
        assertNull(light.value)
        state.value = true to false
        runCurrent()
        val restored = assertNotNull(light.value)
        foreground.pause(viewfinder)
        runCurrent()
        assertNull(light.value)
        foreground.resume(viewfinder)
        runCurrent()
        assertNotSame(restored, assertNotNull(light.value))
    }

    @Test fun onlyWaitsForTheRemainingWarmup() = runTest {
        val light = ScreenLight(Any())
        fun clockNs() = (testScheduler.currentTime + 1) * 1_000_000L
        val firstShot = async { light.awaitSettled(350, ::clockNs) }
        advanceTimeBy(500)
        assertEquals(false, firstShot.isCompleted)
        val presented = clockNs()
        light.presentedAtNs.complete(presented)
        advanceTimeBy(349)
        assertEquals(false, firstShot.isCompleted)
        advanceTimeBy(1)
        runCurrent()
        assertEquals(presented, firstShot.await())
        val nextShot = async { light.awaitSettled(350, ::clockNs) }
        runCurrent()
        assertEquals(true, nextShot.isCompleted)
        assertEquals(presented, nextShot.await())
    }
}
