package com.rawr.camera.ui

import android.os.SystemClock
import android.view.Window
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.compositionLocalOf
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.ColorMatrix
import androidx.compose.ui.graphics.Paint
import androidx.lifecycle.compose.LifecycleResumeEffect
import com.rawr.camera.integration.ScreenLight
import kotlinx.coroutines.launch

internal val LocalScreenFlash = compositionLocalOf { false }

@Composable
internal fun ScreenFlashHost(window: Window, light: ScreenLight?, content: @Composable () -> Unit) {
    val scope = rememberCoroutineScope()
    if (light != null) {
        LifecycleResumeEffect(window, light) {
            val oldBrightness = window.attributes.screenBrightness
            window.attributes = window.attributes.apply { screenBrightness = 1f }
            val ready = scope.launch {
                // Cross a complete draw before allowing the camera to meter the illuminated scene.
                withFrameNanos { }
                withFrameNanos { }
                light.presentedAtNs.complete(SystemClock.elapsedRealtimeNanos())
            }
            onPauseOrDispose {
                ready.cancel()
                window.attributes = window.attributes.apply { screenBrightness = oldBrightness }
            }
        }
    }
    CompositionLocalProvider(LocalScreenFlash provides (light != null), content = content)
}

// Convert only the opaque control panels to white with dark labels. Subtracting R+B
// from each channel inverts greys while keeping the red record/stop glyph red.
// Never apply this layer to the camera SurfaceView or the encoded image.
internal fun Modifier.screenFlashPanel(active: Boolean): Modifier = if (!active) this else drawWithCache {
    val paint = Paint().apply {
        colorFilter = ColorFilter.colorMatrix(ColorMatrix(floatArrayOf(
             0f, 0f, -1f, 0f, 255f,
            -1f, 1f, -1f, 0f, 255f,
            -1f, 0f,  0f, 0f, 255f,
             0f, 0f,  0f, 1f,   0f
        )))
    }
    val bounds = Rect(Offset.Zero, size)
    onDrawWithContent {
        val canvas = drawContext.canvas
        canvas.saveLayer(bounds, paint)
        drawContent()
        canvas.restore()
    }
}
