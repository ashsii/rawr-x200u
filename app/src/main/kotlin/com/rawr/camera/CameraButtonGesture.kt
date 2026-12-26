package com.rawr.camera

/** Act on the first down and consume the rest of that press even if focus changes. */
internal class CameraButtonGesture {
    enum class Result { Pass, Consume, Open, Shutter }

    private var device = 0
    private var code = 0
    private var scan = 0
    private var held = false

    fun reset() {
        held = false
    }

    fun press(
        deviceId: Int, keyCode: Int, scanCode: Int,
        down: Boolean, repeat: Boolean, canceled: Boolean, inViewfinder: Boolean
    ): Result {
        if (!down || repeat || canceled) {
            if (!held || deviceId != device || keyCode != code || scanCode != scan) return Result.Pass
            if (!down || canceled) held = false
            return Result.Consume
        }

        device = deviceId
        code = keyCode
        scan = scanCode
        held = true
        return if (inViewfinder) Result.Shutter else Result.Open
    }
}
