package io.github.gianbello2007.tembed.ui

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp
import io.github.gianbello2007.tembed.R

/** The colors of the screen of the board (include/ui/Theme.h). */
object Palette {
    val ink = Color(0xFF201C18)
    val surface = Color(0xFF302C28)
    val surfaceHigh = Color(0xFF403C38)
    val cream = Color(0xFFFAF9F5)
    val accent = Color(0xFFD97757)
    val good = Color(0xFF98B870)
    val warning = Color(0xFFE8B858)
}

private val dark = darkColorScheme(
    primary = Palette.accent,
    onPrimary = Color(0xFF2A1109),
    primaryContainer = Color(0xFF583428),
    onPrimaryContainer = Color(0xFFFFDBCF),
    secondary = Color(0xFFD3C4BC),
    onSecondary = Palette.ink,
    secondaryContainer = Color(0xFF4A423C),
    onSecondaryContainer = Palette.cream,
    background = Palette.ink,
    onBackground = Palette.cream,
    surface = Palette.ink,
    onSurface = Palette.cream,
    surfaceVariant = Palette.surface,
    onSurfaceVariant = Color(0xFFB0AEA5),
    surfaceContainerLowest = Color(0xFF181410),
    surfaceContainerLow = Color(0xFF282420),
    surfaceContainer = Color(0xFF2A2622),
    surfaceContainerHigh = Palette.surface,
    surfaceContainerHighest = Palette.surfaceHigh,
    outline = Color(0xFF88847B),
    outlineVariant = Color(0xFF484440),
    error = Color(0xFFF8A098),
    onError = Color(0xFF482020),
    errorContainer = Color(0xFF482020),
    onErrorContainer = Color(0xFFF8A098),
)

private val light = lightColorScheme(
    primary = Color(0xFFA8492B),
    onPrimary = Color.White,
    primaryContainer = Color(0xFFF6DDD3),
    onPrimaryContainer = Color(0xFF5A2413),
    secondary = Color(0xFF6B5D55),
    onSecondary = Color.White,
    secondaryContainer = Color(0xFFECE4DB),
    onSecondaryContainer = Palette.ink,
    background = Palette.cream,
    onBackground = Palette.ink,
    surface = Palette.cream,
    onSurface = Palette.ink,
    surfaceVariant = Color(0xFFF0EEE6),
    onSurfaceVariant = Color(0xFF66625A),
    surfaceContainerLowest = Color.White,
    surfaceContainerLow = Color(0xFFF5F3EC),
    surfaceContainer = Color(0xFFF2F0E8),
    surfaceContainerHigh = Color(0xFFEFECE3),
    surfaceContainerHighest = Color(0xFFE8E5DB),
    outline = Color(0xFF85817A),
    outlineVariant = Color(0xFFDDD9CE),
    error = Color(0xFFB3322B),
    onError = Color.White,
    errorContainer = Color(0xFFF9DEDB),
    onErrorContainer = Color(0xFF7A1F1A),
)

val Serif = FontFamily(Font(R.font.source_serif, FontWeight.Medium))

private val type = Typography().run {
    copy(
        headlineMedium = headlineMedium.copy(fontFamily = Serif, fontWeight = FontWeight.Medium),
        headlineSmall = headlineSmall.copy(fontFamily = Serif, fontWeight = FontWeight.Medium),
        titleLarge = titleLarge.copy(fontFamily = Serif, fontWeight = FontWeight.Medium, fontSize = 22.sp),
    )
}

@Composable
fun TEmbedTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = if (isSystemInDarkTheme()) dark else light, typography = type, content = content)
}
