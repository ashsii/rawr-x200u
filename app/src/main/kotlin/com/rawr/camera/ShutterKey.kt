package com.rawr.camera

import android.content.Context
import android.view.KeyEvent

// Scan codes are device-specific. Keep the learned binding local, outside camera presets.
internal data class ShutterKey(val code: Int, val scan: Int) {
    companion object {
        private const val PREFS = "hardware_shutter"

        fun preferences(context: Context) = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

        // Volume shortcuts are local to the viewfinder, even if saved during calibration.
        fun matchesShortcut(code: Int, scan: Int, custom: ShutterKey?): Boolean =
            code != KeyEvent.KEYCODE_VOLUME_DOWN && code != KeyEvent.KEYCODE_VOLUME_UP &&
                code != KeyEvent.KEYCODE_VOLUME_MUTE && matches(code, scan, custom)

        fun matches(code: Int, scan: Int, custom: ShutterKey?): Boolean =
            code == KeyEvent.KEYCODE_CAMERA || code == KeyEvent.KEYCODE_VOLUME_DOWN ||
                (custom != null && custom.code == code && custom.scan == scan)

        fun candidate(code: Int, scan: Int): ShutterKey? = when (code) {
            KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_HOME,
            KeyEvent.KEYCODE_POWER, KeyEvent.KEYCODE_FOCUS -> null
            KeyEvent.KEYCODE_UNKNOWN -> if (scan == 0) null else ShutterKey(code, scan)
            else -> ShutterKey(code, scan)
        }

        fun load(context: Context): ShutterKey? {
            val prefs = preferences(context)
            if (!prefs.contains("code")) return null
            return candidate(prefs.getInt("code", 0), prefs.getInt("scan", 0))
        }

        fun save(context: Context, key: ShutterKey?) {
            val editor = preferences(context).edit()
            if (key == null) editor.clear()
            else editor.putInt("code", key.code).putInt("scan", key.scan)
            editor.apply()
        }
    }
}
