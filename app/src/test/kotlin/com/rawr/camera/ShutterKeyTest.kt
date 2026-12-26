package com.rawr.camera

import android.view.KeyEvent
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ShutterKeyTest {
    @Test fun onlyCameraOrLearnedNonVolumeButtonCanLaunch() {
        val custom = ShutterKey(501, 212)
        assertTrue(ShutterKey.matchesShortcut(KeyEvent.KEYCODE_CAMERA, 0, null))
        assertTrue(ShutterKey.matchesShortcut(501, 212, custom))
        assertFalse(ShutterKey.matchesShortcut(501, 213, custom))
        assertFalse(ShutterKey.matchesShortcut(KeyEvent.KEYCODE_VOLUME_DOWN, 114, null))
        val volume = ShutterKey(KeyEvent.KEYCODE_VOLUME_UP, 115)
        assertFalse(ShutterKey.matchesShortcut(volume.code, volume.scan, volume))
    }

    @Test fun defaultsRemainActiveWithACustomButton() {
        val custom = ShutterKey(501, 212)
        assertTrue(ShutterKey.matches(KeyEvent.KEYCODE_CAMERA, 0, custom))
        assertTrue(ShutterKey.matches(KeyEvent.KEYCODE_VOLUME_DOWN, 114, custom))
        assertFalse(ShutterKey.matches(KeyEvent.KEYCODE_VOLUME_UP, 115, custom))
        assertFalse(ShutterKey.matches(501, 212, null))
        assertTrue(ShutterKey.matches(501, 212, custom))
        assertFalse(ShutterKey.matches(501, 213, custom))
    }

    @Test fun unknownKeysRequireADistinctScanCode() {
        val custom = ShutterKey.candidate(KeyEvent.KEYCODE_UNKNOWN, 212)
        assertTrue(ShutterKey.matches(KeyEvent.KEYCODE_UNKNOWN, 212, custom))
        assertFalse(ShutterKey.matches(KeyEvent.KEYCODE_UNKNOWN, 213, custom))
        assertNull(ShutterKey.candidate(KeyEvent.KEYCODE_UNKNOWN, 0))
    }

    @Test fun halfPressAndBackCannotBeLearned() {
        assertNull(ShutterKey.candidate(KeyEvent.KEYCODE_FOCUS, 528))
        assertNull(ShutterKey.candidate(KeyEvent.KEYCODE_BACK, 158))
    }
}
