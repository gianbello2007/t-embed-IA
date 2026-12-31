package io.github.gianbello2007.tembed.ui

import android.graphics.Bitmap
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.IntSize
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.repeatOnLifecycle
import io.github.gianbello2007.tembed.protocol.BoardClient
import io.github.gianbello2007.tembed.protocol.ScreenCodec
import java.io.IOException
import java.nio.ShortBuffer
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.awaitCancellation
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull

enum class Watching {
    OFF,

    /** A picture now and another when the board changes to another screen. */
    GLANCE,

    LIVE,
}

/** The last picture of the screen of the board. */
class BoardScreen {
    var image by mutableStateOf<ImageBitmap?>(null)
        private set

    // The one being drawn is never the one being written.
    private val bitmaps = Array(3) { Bitmap.createBitmap(WIDTH, HEIGHT, Bitmap.Config.RGB_565) }
    private var next = 0

    fun show(codec: ScreenCodec) {
        if (codec.width != WIDTH || codec.height != HEIGHT) return
        val bitmap = bitmaps[next]
        next = (next + 1) % bitmaps.size
        bitmap.copyPixelsFromBuffer(ShortBuffer.wrap(codec.pixels))
        image = bitmap.asImageBitmap()
    }

    fun clear() {
        image = null
    }

    companion object {
        const val WIDTH = 320
        const val HEIGHT = 170
    }
}

/** Follows the screen of the board while the app is in front. */
@Composable
fun rememberBoardScreen(board: BoardClient?, watching: Watching): BoardScreen {
    val screen = remember { BoardScreen() }
    val how by rememberUpdatedState(watching)
    val owner = LocalLifecycleOwner.current
    LaunchedEffect(board) {
        if (board == null) return@LaunchedEffect screen.clear()
        owner.repeatOnLifecycle(Lifecycle.State.STARTED) {
            snapshotFlow { how }.collectLatest { how ->
                when (how) {
                    Watching.OFF -> Unit
                    Watching.LIVE -> board.watching(25, screen::show) { awaitCancellation() }
                    Watching.GLANCE -> board.status.map { it?.screen }.distinctUntilChanged().collectLatest {
                        delay(450.milliseconds)  // the change of screen is animated
                        val seen = CompletableDeferred<Unit>()
                        board.watching(250, { codec ->
                            screen.show(codec)
                            seen.complete(Unit)
                        }) { withTimeoutOrNull(5.seconds) { seen.await() } }
                    }
                }
            }
        }
    }
    return screen
}

private suspend fun BoardClient.watching(everyMs: Int, show: (ScreenCodec) -> Unit, block: suspend () -> Unit) {
    try {
        watch(everyMs, show)
        try {
            block()
        } finally {
            withContext(NonCancellable) { if (alive) stopWatching() }
        }
    } catch (_: IOException) {
        // The connection ended, or the board has no memory for it now.
    }
}

@Composable
fun BoardPicture(screen: BoardScreen, modifier: Modifier = Modifier) {
    Canvas(
        modifier
            .aspectRatio(BoardScreen.WIDTH / BoardScreen.HEIGHT.toFloat())
            .semantics { contentDescription = "Tela do T-Embed" },
    ) {
        val image = screen.image
        if (image == null) {
            drawRect(Palette.ink)
        } else {
            drawImage(image, dstSize = IntSize(size.width.toInt(), size.height.toInt()), filterQuality = FilterQuality.Medium)
        }
    }
}
