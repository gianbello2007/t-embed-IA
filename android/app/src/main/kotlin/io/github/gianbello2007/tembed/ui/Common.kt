package io.github.gianbello2007.tembed.ui

import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.keyframes
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import java.text.NumberFormat
import java.util.Locale

val ptBr: Locale = Locale.forLanguageTag("pt-BR")

private fun number(value: Double, places: Int) = NumberFormat.getInstance(ptBr).apply {
    minimumFractionDigits = 0
    maximumFractionDigits = places
}.format(value)

fun sizeText(bytes: Long): String = when {
    bytes < 1000 -> "$bytes B"
    bytes < 1_000_000 -> "${number(bytes / 1e3, 0)} KB"
    bytes < 1_000_000_000 -> "${number(bytes / 1e6, 1)} MB"
    else -> "${number(bytes / 1e9, 1)} GB"
}

fun decimal(value: Float): String = number(value.toDouble(), 1)

fun durationText(minutes: Long): String = when {
    minutes < 1 -> "menos de 1 min"
    minutes < 60 -> "$minutes min"
    minutes < 24 * 60 -> if (minutes % 60 == 0L) "${minutes / 60} h" else "${minutes / 60} h ${minutes % 60} min"
    else -> "${minutes / (24 * 60)} d ${minutes / 60 % 24} h"
}

fun plural(n: Int, one: String, many: String) = if (n == 1) "1 $one" else "$n $many"

/** The top of a screen. */
@Composable
fun TopBar(title: String, onBack: (() -> Unit)? = null, actions: @Composable RowScope.() -> Unit = {}) {
    Row(
        Modifier
            .windowInsetsPadding(WindowInsets.statusBars)
            .fillMaxWidth()
            .height(60.dp)
            .padding(start = if (onBack == null) 20.dp else 4.dp, end = 4.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (onBack != null) IconButton(onBack) { Icon(Icons.Back, "Voltar") }
        Text(
            title,
            Modifier.weight(1f).semantics { heading() },
            style = MaterialTheme.typography.headlineSmall,
            maxLines = 1,
            overflow = TextOverflow.MiddleEllipsis,
        )
        actions()
    }
}

/** An empty or waiting screen: the mascot, what is going on and what to do. */
@Composable
fun Message(title: String, detail: String, mood: Mood, modifier: Modifier = Modifier, action: @Composable () -> Unit = {}) {
    Column(
        modifier.fillMaxWidth().padding(horizontal = 32.dp, vertical = 24.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(12.dp, Alignment.CenterVertically),
    ) {
        Mascot(mood, Modifier.size(width = 126.dp, height = 84.dp))
        Text(title, style = MaterialTheme.typography.titleLarge, textAlign = TextAlign.Center)
        Text(
            detail,
            Modifier.widthIn(max = 360.dp),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            textAlign = TextAlign.Center,
        )
        action()
    }
}

enum class Mood { AWAKE, WALKING, SLEEPING, SAD }

/** The little orange companion of the board (src/ui/Mascot.cpp): 18 units wide, 12 tall with room to jump. */
@Composable
fun Mascot(mood: Mood, modifier: Modifier = Modifier) {
    val time = rememberInfiniteTransition(label = "mascote")
    val step by time.animateFloat(0f, 4f, infiniteRepeatable(tween(520, easing = LinearEasing)), label = "passo")
    val breath by time.animateFloat(0f, 0.6f, infiniteRepeatable(tween(1600), RepeatMode.Reverse), label = "respira")
    val blink by time.animateFloat(
        0f,
        0f,
        infiniteRepeatable(
            keyframes {
                durationMillis = 4100
                0f at 0
                0f at 3900
                1f at 3901
                1f at 4060
                0f at 4061
            },
        ),
        label = "pisca",
    )
    val eyes = MaterialTheme.colorScheme.background
    Canvas(modifier.aspectRatio(1.5f)) {
        val u = size.width / 18f
        val top = size.height - 10 * u
        fun unit(x: Float, y: Float, w: Float, h: Float, color: Color = Palette.accent) =
            drawRect(color, Offset(x * u, top + y * u), Size(w * u, h * u))
        val frame = if (mood == Mood.WALKING) step.toInt() % 4 else -1
        val lift = if (frame == 0 || frame == 2) -0.3f else 0f
        val squash = if (mood == Mood.SLEEPING) breath else 0f
        for ((i, x) in listOf(4f, 6f, 11f, 13f).withIndex()) {
            val up = frame == 0 && i % 2 == 0 || frame == 2 && i % 2 == 1
            unit(x, 7.9f + lift, 1f, if (up) 1.1f else 2.1f - lift)
        }
        unit(3f, squash + lift, 12f, 8f - squash)
        val arms = 4f + squash / 2 + lift + if (mood == Mood.SAD) 1f else 0f
        unit(1f, arms, 2.02f, 2f)
        unit(14.98f, arms, 2.02f, 2f)
        for (x in listOf(5f, 12f)) {
            when {
                mood == Mood.SLEEPING || blink > 0.5f -> unit(x - 0.5f, 3.2f + squash + lift, 2f, 0.5f, eyes)
                mood == Mood.WALKING -> unit(x + 0.6f, 2f + lift, 1f, 2f, eyes)
                mood == Mood.SAD -> unit(x, 2.8f, 1f, 2f, eyes)
                else -> unit(x, 2f, 1f, 2f, eyes)
            }
        }
    }
}

@Composable
fun InfoRow(icon: ImageVector, label: String, value: String, tint: Color = MaterialTheme.colorScheme.onSurfaceVariant) {
    Row(
        Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 11.dp).semantics(mergeDescendants = true) {},
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        Icon(icon, null, Modifier.size(20.dp), tint = tint)
        Text(label, style = MaterialTheme.typography.bodyLarge)
        Text(
            value,
            Modifier.weight(1f),
            style = MaterialTheme.typography.bodyMedium,
            color = MaterialTheme.colorScheme.onSurfaceVariant,
            textAlign = TextAlign.End,
        )
    }
}
