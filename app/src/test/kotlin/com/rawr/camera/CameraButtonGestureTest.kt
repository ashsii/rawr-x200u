package com.rawr.camera

import com.rawr.camera.CameraButtonGesture.Result
import org.junit.Assert.assertEquals
import org.junit.Test

class CameraButtonGestureTest {
    private val gesture = CameraButtonGesture()

    private fun key(
        down: Boolean = true, repeat: Boolean = false, canceled: Boolean = false,
        device: Int = 1, scan: Int = 212, foreground: Boolean = false
    ) = gesture.press(device, 27, scan, down, repeat, canceled, foreground)

    @Test fun firstPressOpensAndOnlyTheNextPressFiresTheShutter() {
        assertEquals(Result.Open, key())
        assertEquals(Result.Consume, key(repeat = true, foreground = true))
        assertEquals(Result.Consume, key(down = false, foreground = true))
        assertEquals(Result.Shutter, key(foreground = true))
        assertEquals(Result.Consume, key(repeat = true, foreground = true))
        assertEquals(Result.Consume, key(down = false))
    }

    @Test fun eachBackgroundPressCanOpenImmediately() {
        repeat(2) {
            assertEquals(Result.Open, key())
            assertEquals(Result.Consume, key(repeat = true))
            assertEquals(Result.Consume, key(down = false))
        }
    }

    @Test fun unrelatedReleasesAndRepeatsPassThrough() {
        assertEquals(Result.Pass, key(repeat = true))
        assertEquals(Result.Open, key())
        assertEquals(Result.Pass, key(down = false, device = 2))
        assertEquals(Result.Pass, key(repeat = true, scan = 213))
        assertEquals(Result.Consume, key(down = false))
        assertEquals(Result.Pass, key(down = false))
    }

    @Test fun cancellationAndServiceResetClearTheHeldButton() {
        assertEquals(Result.Pass, key(canceled = true))
        assertEquals(Result.Shutter, key(foreground = true))
        assertEquals(Result.Consume, key(down = false, canceled = true))
        assertEquals(Result.Pass, key(repeat = true))
        assertEquals(Result.Open, key())
        gesture.reset()
        assertEquals(Result.Pass, key(down = false))
    }
}
