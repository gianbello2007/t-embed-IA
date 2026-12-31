package io.github.gianbello2007.tembed.ui

import android.content.ContentValues
import android.content.Context
import android.content.Intent
import android.graphics.Bitmap
import android.net.Uri
import android.os.Environment
import android.provider.MediaStore
import android.view.HapticFeedbackConstants
import android.view.WindowManager
import androidx.activity.compose.LocalActivity
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.sizeIn
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.FilledIconButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.SnackbarDuration
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.SnackbarResult
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.asAndroidBitmap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.input.pointer.PointerEventTimeoutCancellationException
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.semantics.CustomAccessibilityAction
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.customActions
import androidx.compose.ui.semantics.onClick
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.gianbello2007.tembed.protocol.BoardClient
import io.github.gianbello2007.tembed.protocol.Press
import java.io.IOException
import java.text.SimpleDateFormat
import java.util.Date
import kotlin.math.PI
import kotlin.math.atan2
import kotlin.math.hypot
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** The screen of the board, live, and its knob and button under the thumb. */
@Composable
fun ControlScreen(board: BoardClient?, picture: BoardScreen, snackbar: SnackbarHostState, onBack: () -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    val activity = LocalActivity.current
    DisposableEffect(activity) {
        activity?.window?.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        onDispose { activity?.window?.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON) }
    }
    Column(Modifier.fillMaxSize().imePadding().navigationBarsPadding()) {
        TopBar("Controle remoto", onBack) {
            IconButton(
                onClick = {
                    val image = picture.image?.asAndroidBitmap()?.copy(Bitmap.Config.ARGB_8888, false) ?: return@IconButton
                    scope.launch {
                        val uri = withContext(Dispatchers.IO) { savePicture(context, image) }
                        if (uri == null) {
                            snackbar.showSnackbar("O celular não deixou salvar a imagem.")
                        } else if (snackbar.showSnackbar("Imagem salva em Imagens/T-Embed", "Enviar", duration = SnackbarDuration.Short) ==
                            SnackbarResult.ActionPerformed
                        ) {
                            share(context, uri, "image/png")
                        }
                    }
                },
                enabled = picture.image != null,
            ) { Icon(Icons.Camera, "Salvar a imagem da tela") }
        }
        if (board == null) {
            Message(
                "Reconectando…",
                "O controle volta assim que o T-Embed responder.",
                Mood.WALKING,
                Modifier.weight(1f),
            )
            return@Column
        }
        val status by board.status.collectAsStateWithLifecycle()
        val writing = status?.keyboard == true
        BoxWithConstraints(Modifier.weight(1f).fillMaxWidth()) {
            if (maxWidth > maxHeight * 1.25f && maxWidth > 560.dp) {
                Row(
                    Modifier.fillMaxSize().padding(horizontal = 16.dp, vertical = 8.dp),
                    horizontalArrangement = Arrangement.spacedBy(24.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Column(Modifier.weight(1.6f), verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        BoardPicture(picture, Modifier.weight(1f, fill = false).clip(RoundedCornerShape(12.dp)))
                        if (writing) Writing(board, snackbar)
                    }
                    Controls(board, wide = true, Modifier.weight(1f).fillMaxHeight())
                }
            } else {
                Column(Modifier.fillMaxSize().padding(horizontal = 12.dp), horizontalAlignment = Alignment.CenterHorizontally) {
                    BoardPicture(picture, Modifier.fillMaxWidth().widthIn(max = 640.dp).clip(RoundedCornerShape(14.dp)))
                    AnimatedVisibility(writing) { Writing(board, snackbar) }
                    Controls(board, wide = false, Modifier.weight(1f).fillMaxWidth())
                }
            }
        }
    }
}

/** The keyboard of the phone for the text field open on the board. */
@Composable
private fun Writing(board: BoardClient, snackbar: SnackbarHostState) {
    var text by rememberSaveable { mutableStateOf("") }
    var sending by remember { mutableStateOf(false) }
    val scope = rememberCoroutineScope()
    fun send(done: Boolean) {
        if (sending) return
        sending = true
        scope.launch {
            try {
                board.type(text, done)
                text = ""
            } catch (e: IOException) {
                snackbar.showSnackbar(e.message ?: "O texto não foi.")
            } finally {
                sending = false
            }
        }
    }
    Row(
        Modifier.fillMaxWidth().padding(top = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        OutlinedTextField(
            text,
            { text = it },
            Modifier.weight(1f),
            placeholder = { Text("Escreva no T-Embed") },
            shape = RoundedCornerShape(18.dp),
            maxLines = 4,
            keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Sentences, imeAction = ImeAction.Send),
            keyboardActions = KeyboardActions(onSend = { if (text.isNotEmpty()) send(done = false) }),
        )
        FilledIconButton({ send(done = false) }, enabled = text.isNotEmpty() && !sending) { Icon(Icons.Send, "Pôr o texto no T-Embed") }
        TextButton({ send(done = true) }, enabled = !sending) { Text("Concluir") }
    }
}

@Composable
private fun Controls(board: BoardClient, wide: Boolean, modifier: Modifier) {
    val view = LocalView.current
    fun press(press: Press) {
        view.performHapticFeedback(
            when (press) {
                Press.TURN_LEFT, Press.TURN_RIGHT -> HapticFeedbackConstants.CLOCK_TICK
                Press.HOLD, Press.BACK_HOLD -> HapticFeedbackConstants.LONG_PRESS
                else -> HapticFeedbackConstants.VIRTUAL_KEY
            },
        )
        board.press(press)
    }
    if (wide) {
        Row(
            modifier.padding(vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(14.dp, Alignment.End),
        ) {
            Pushable("Voltar", "segure: Início", 14.dp, onClick = { press(Press.BACK) }, onHold = { press(Press.BACK_HOLD) })
            Box(Modifier.weight(1f, fill = false).sizeIn(maxWidth = 320.dp, maxHeight = 320.dp)) { Knob(::press) }
        }
        return
    }
    Column(
        modifier.padding(vertical = 10.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(14.dp, Alignment.CenterVertically),
    ) {
        Box(Modifier.weight(1f, fill = false).sizeIn(maxWidth = 320.dp, maxHeight = 320.dp)) { Knob(::press) }
        Pushable("Voltar", "segure: Início", 64.dp, onClick = { press(Press.BACK) }, onHold = { press(Press.BACK_HOLD) })
    }
}

/**
 * The knob: turning the ring turns the encoder a step at a time, a touch on
 * one side of it is one step, and the middle is its button.
 */
@Composable
private fun Knob(onPress: (Press) -> Unit) {
    val press by rememberUpdatedState(onPress)
    var angle by remember { mutableFloatStateOf(0f) }
    var pushed by remember { mutableStateOf(false) }
    val colors = MaterialTheme.colorScheme
    BoxWithConstraints(
        Modifier
            .aspectRatio(1f)
            .fillMaxSize()
            .semantics {
                contentDescription = "Botão giratório"
                onClick("Clicar") {
                    press(Press.CLICK)
                    true
                }
                customActions = listOf(
                    CustomAccessibilityAction("Girar para a direita") { press(Press.TURN_RIGHT); true },
                    CustomAccessibilityAction("Girar para a esquerda") { press(Press.TURN_LEFT); true },
                    CustomAccessibilityAction("Segurar") { press(Press.HOLD); true },
                )
            }
            .pointerInput(Unit) {
                awaitEachGesture {
                    val down = awaitFirstDown()
                    down.consume()
                    val center = Offset(size.width / 2f, size.height / 2f)
                    fun around(at: Offset) = atan2(at.y - center.y, at.x - center.x) * 180f / PI.toFloat()
                    val from = down.position - center
                    val radius = size.width / 2f
                    if (hypot(from.x, from.y) < radius * CENTER) {
                        pushed = true
                        try {
                            withTimeout(HOLD_MS) { while (awaitPointerEvent().changes.any { it.pressed }) Unit }
                            press(Press.CLICK)
                        } catch (_: PointerEventTimeoutCancellationException) {
                            press(Press.HOLD)
                            while (awaitPointerEvent().changes.any { it.pressed }) Unit
                        } finally {
                            pushed = false
                        }
                        return@awaitEachGesture
                    }
                    var before = around(down.position)
                    var pending = 0f
                    var travelled = 0f
                    while (true) {
                        val change = awaitPointerEvent().changes.firstOrNull { it.id == down.id } ?: break
                        if (!change.pressed) break
                        val now = around(change.position)
                        var delta = now - before
                        if (delta > 180) delta -= 360 else if (delta < -180) delta += 360
                        before = now
                        angle += delta
                        pending += delta
                        travelled += kotlin.math.abs(delta)
                        while (pending >= STEP) {
                            pending -= STEP
                            press(Press.TURN_RIGHT)
                        }
                        while (pending <= -STEP) {
                            pending += STEP
                            press(Press.TURN_LEFT)
                        }
                        change.consume()
                    }
                    if (travelled < 6f) press(if (from.x > 0) Press.TURN_RIGHT else Press.TURN_LEFT)
                }
            },
        contentAlignment = Alignment.Center,
    ) {
        Canvas(Modifier.fillMaxSize()) {
            val r = size.minDimension / 2
            drawCircle(colors.surfaceContainerHigh, r)
            rotate(angle) {
                for (i in 0 until 36) {
                    rotate(i * 10f) {
                        val long = i % 9 == 0
                        drawLine(
                            if (long) colors.primary else colors.outlineVariant,
                            center + Offset(0f, -r * 0.93f),
                            center + Offset(0f, -r * if (long) 0.80f else 0.86f),
                            strokeWidth = if (long) 4.dp.toPx() else 2.dp.toPx(),
                            cap = StrokeCap.Round,
                        )
                    }
                }
            }
            drawCircle(if (pushed) colors.primary else colors.surfaceContainerHighest, r * CENTER)
            drawCircle(colors.outlineVariant, r * CENTER, style = Stroke(1.dp.toPx()))
        }
        // Halfway between the middle and the marks of the ring.
        Row(Modifier.fillMaxWidth().padding(horizontal = maxOf(0.dp, maxWidth * 0.185f - 12.dp)), horizontalArrangement = Arrangement.SpaceBetween) {
            Icon(Icons.Left, null, Modifier.size(24.dp), tint = colors.onSurfaceVariant)
            Icon(Icons.Right, null, Modifier.size(24.dp), tint = colors.onSurfaceVariant)
        }
        Hint("Clique", if (maxWidth > 250.dp) "segure: opções" else null, if (pushed) colors.onPrimary else colors.onSurface)
    }
}

@Composable
private fun Hint(title: String, detail: String?, color: Color) {
    Column(horizontalAlignment = Alignment.CenterHorizontally) {
        Text(title, color = color, style = MaterialTheme.typography.titleMedium)
        if (detail != null) {
            Text(detail, color = color.copy(alpha = 0.7f), style = MaterialTheme.typography.labelMedium, textAlign = TextAlign.Center)
        }
    }
}

@Composable
private fun Pushable(title: String, detail: String, side: Dp, onClick: () -> Unit, onHold: () -> Unit) {
    val click by rememberUpdatedState(onClick)
    val hold by rememberUpdatedState(onHold)
    var pushed by remember { mutableStateOf(false) }
    val colors = MaterialTheme.colorScheme
    Box(
        Modifier
            .clip(RoundedCornerShape(20.dp))
            .background(if (pushed) colors.primary else colors.surfaceContainerHigh)
            .semantics(mergeDescendants = true) {
                onClick { click(); true }
                customActions = listOf(CustomAccessibilityAction("Início") { hold(); true })
            }
            .pointerInput(Unit) {
                awaitEachGesture {
                    awaitFirstDown().consume()
                    pushed = true
                    try {
                        withTimeout(HOLD_MS) { while (awaitPointerEvent().changes.any { it.pressed }) Unit }
                        click()
                    } catch (_: PointerEventTimeoutCancellationException) {
                        hold()
                        while (awaitPointerEvent().changes.any { it.pressed }) Unit
                    } finally {
                        pushed = false
                    }
                }
            }
            .padding(horizontal = side, vertical = 12.dp),
        contentAlignment = Alignment.Center,
    ) { Hint(title, detail, if (pushed) colors.onPrimary else colors.onSurface) }
}

private const val CENTER = 0.46f  // of the radius
private const val STEP = 20f  // degrees per step of the encoder
private const val HOLD_MS = 500L

/** Four times larger, each point still sharp. */
private fun savePicture(context: Context, image: Bitmap): Uri? = try {
    val large = Bitmap.createScaledBitmap(image, image.width * 4, image.height * 4, false)
    val name = "T-Embed ${SimpleDateFormat("yyyy-MM-dd HH.mm.ss", ptBr).format(Date())}.png"
    context.contentResolver.insert(
        MediaStore.Images.Media.EXTERNAL_CONTENT_URI,
        ContentValues().apply {
            put(MediaStore.MediaColumns.DISPLAY_NAME, name)
            put(MediaStore.MediaColumns.MIME_TYPE, "image/png")
            put(MediaStore.MediaColumns.RELATIVE_PATH, "${Environment.DIRECTORY_PICTURES}/T-Embed")
        },
    )?.also { uri -> context.contentResolver.openOutputStream(uri)!!.use { large.compress(Bitmap.CompressFormat.PNG, 100, it) } }
} catch (_: IOException) {
    null
}

fun share(context: Context, uri: Uri, mime: String) {
    val intent = Intent(Intent.ACTION_SEND).setType(mime).putExtra(Intent.EXTRA_STREAM, uri).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
    context.startActivity(Intent.createChooser(intent, null))
}
