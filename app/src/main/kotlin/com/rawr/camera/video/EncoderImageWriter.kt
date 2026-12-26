package com.rawr.camera.video

import android.graphics.ImageFormat
import android.hardware.DataSpace
import android.hardware.HardwareBuffer
import android.media.Image
import android.media.ImageWriter
import android.view.Surface
import androidx.annotation.Keep
import java.time.Duration

/** JNI owns the slot indices. Only the feeder touches the writer after warm-up. */
@Keep
internal class EncoderImageWriter(surface: Surface, count: Int, tenBit: Boolean) : AutoCloseable {
    private val images = arrayOfNulls<Image>(count)
    private val timeout = Duration.ofMillis(250)
    private val writer = ImageWriter.newInstance(
        surface, count, if (tenBit) ImageFormat.YCBCR_P010 else ImageFormat.YUV_420_888
    )

    fun dequeue(slot: Int): HardwareBuffer {
        val image = writer.dequeueInputImage()
        images[slot] = image
        // The previous encoder read must be complete before the GPU may overwrite this buffer.
        // A freshly allocated buffer has no release fence. Some Android builds return
        // false from await() on that empty fence immediately, even with a long timeout.
        image.fence.use { fence ->
            if (fence.isValid) check(fence.await(timeout)) { "Encoder input fence timed out" }
        }
        return checkNotNull(image.hardwareBuffer)
    }

    fun queue(slot: Int, timestampNs: Long) {
        val image = checkNotNull(images[slot])
        image.timestamp = timestampNs
        image.dataSpace = DataSpace.DATASPACE_BT709
        writer.queueInputImage(image)
        images[slot] = null
    }

    override fun close() {
        writer.close() // Also returns any unqueued images.
        images.fill(null)
    }
}
