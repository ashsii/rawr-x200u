package com.rawr.camera

import android.accessibilityservice.AccessibilityService
import android.app.KeyguardManager
import android.content.Intent
import android.content.SharedPreferences
import android.view.KeyEvent
import android.view.accessibility.AccessibilityEvent
import java.lang.ref.WeakReference
import kotlinx.coroutines.flow.MutableStateFlow

/** Opt-in hardware shortcut. Android binds this service; no worker, wake lock or window monitoring. */
class CameraButtonService : AccessibilityService() {
    private val gesture = CameraButtonGesture()
    private var custom: ShutterKey? = null
    private val preferenceListener = SharedPreferences.OnSharedPreferenceChangeListener { _, _ ->
        custom = ShutterKey.load(this)
        gesture.reset()
    }

    override fun onServiceConnected() {
        super.onServiceConnected()
        gesture.reset()
        custom = ShutterKey.load(this)
        ShutterKey.preferences(this).registerOnSharedPreferenceChangeListener(preferenceListener)
        connected.value = true
    }

    override fun onDestroy() {
        connected.value = false
        ShutterKey.preferences(this).unregisterOnSharedPreferenceChangeListener(preferenceListener)
        super.onDestroy()
    }

    override fun onKeyEvent(event: KeyEvent): Boolean {
        if (event.action != KeyEvent.ACTION_DOWN && event.action != KeyEvent.ACTION_UP) return false
        // Calibration may see a vendor key here even if Android never forwards it to the dialog.
        if (learning?.invoke(event) == true) {
            gesture.reset()
            return false
        }
        if (!ShutterKey.matchesShortcut(event.keyCode, event.scanCode, custom)) return false
        if (event.keyCode != KeyEvent.KEYCODE_CAMERA && event.isPrintingKey) return false
        val camera = viewfinder?.get()?.takeIf { it.hasWindowFocus() }
        return when (gesture.press(
            event.deviceId, event.keyCode, event.scanCode,
            down = event.action == KeyEvent.ACTION_DOWN,
            repeat = event.repeatCount != 0,
            canceled = event.isCanceled,
            inViewfinder = camera != null
        )) {
            CameraButtonGesture.Result.Pass -> false
            CameraButtonGesture.Result.Consume -> true
            CameraButtonGesture.Result.Shutter -> camera?.dispatchKeyEvent(event) == true
            CameraButtonGesture.Result.Open -> {
                val locked = getSystemService(KeyguardManager::class.java)?.isKeyguardLocked != false
                // Reuse the existing unlock flow. Never expose the gallery over the keyguard.
                val target = if (locked) CameraIntentActivity::class.java else MainActivity::class.java
                val intent = Intent(this, target).addFlags(
                    Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_REORDER_TO_FRONT or
                        Intent.FLAG_ACTIVITY_SINGLE_TOP
                )
                try {
                    startActivity(intent)
                } catch (_: SecurityException) {
                    // Some OEM background-launch policies reject even an explicit user shortcut.
                    android.widget.Toast.makeText(this, R.string.camera_button_blocked, android.widget.Toast.LENGTH_LONG).show()
                }
                true
            }
        }
    }

    override fun onAccessibilityEvent(event: AccessibilityEvent?) = Unit
    override fun onInterrupt() = gesture.reset()

    internal companion object {
        val connected = MutableStateFlow(false)
        var viewfinder: WeakReference<MainActivity>? = null
        var learning: ((KeyEvent) -> Boolean)? = null
    }
}
