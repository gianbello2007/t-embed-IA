package io.github.gianbello2007.tembed.ui

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.addPathNodes
import androidx.compose.ui.unit.dp

/** Lucide (ISC license), the same family of the icons on the board. */
@Suppress("ktlint:standard:max-line-length")
object Icons {
    private fun icon(path: String) = ImageVector.Builder(
        defaultWidth = 24.dp,
        defaultHeight = 24.dp,
        viewportWidth = 24f,
        viewportHeight = 24f,
    ).addPath(
        pathData = addPathNodes(path),
        stroke = SolidColor(Color.Black),
        strokeLineWidth = 1.75f,
        strokeLineCap = StrokeCap.Round,
        strokeLineJoin = StrokeJoin.Round,
    ).build()

    val Device by lazy { icon("M8 2h8a2 2 0 0 1 2 2v16a2 2 0 0 1 -2 2h-8a2 2 0 0 1 -2 -2v-16a2 2 0 0 1 2 -2z M0 0M12 18h.01") }
    val Cpu by lazy { icon("M0 0M12 20v2 M0 0M12 2v2 M0 0M17 20v2 M0 0M17 2v2 M0 0M2 12h2 M0 0M2 17h2 M0 0M2 7h2 M0 0M20 12h2 M0 0M20 17h2 M0 0M20 7h2 M0 0M7 20v2 M0 0M7 2v2 M6 4h12a2 2 0 0 1 2 2v12a2 2 0 0 1 -2 2h-12a2 2 0 0 1 -2 -2v-12a2 2 0 0 1 2 -2z M9 8h6a1 1 0 0 1 1 1v6a1 1 0 0 1 -1 1h-6a1 1 0 0 1 -1 -1v-6a1 1 0 0 1 1 -1z") }
    val Remote by lazy { icon("M6 11L10 11 M8 9L8 13 M15 12L15.01 12 M18 10L18.01 10 M0 0M17.32 5H6.68a4 4 0 0 0-3.978 3.59l-.017.152C2.604 9.416 2 14.456 2 16a3 3 0 0 0 3 3c1 0 1.5-.5 2-1l1.414-1.414A2 2 0 0 1 9.828 16h4.344a2 2 0 0 1 1.414.586L17 18c.5.5 1 1 2 1a3 3 0 0 0 3-3c0-1.545-.604-6.584-.685-7.258q-.01-.075-.017-.151A4 4 0 0 0 17.32 5") }
    val Folder by lazy { icon("M0 0M20 20a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-7.9a2 2 0 0 1-1.69-.9L9.6 3.9A2 2 0 0 0 7.93 3H4a2 2 0 0 0-2 2v13a2 2 0 0 0 2 2Z") }
    val FolderPlus by lazy { icon("M0 0M12 10v6 M0 0M9 13h6 M0 0M20 20a2 2 0 0 0 2-2V8a2 2 0 0 0-2-2h-7.9a2 2 0 0 1-1.69-.9L9.6 3.9A2 2 0 0 0 7.93 3H4a2 2 0 0 0-2 2v13a2 2 0 0 0 2 2Z") }
    val File by lazy { icon("M0 0M6 22a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h8a2.4 2.4 0 0 1 1.704.706l3.588 3.588A2.4 2.4 0 0 1 20 8v12a2 2 0 0 1-2 2z M0 0M14 2v5a1 1 0 0 0 1 1h5") }
    val FileText by lazy { icon("M0 0M6 22a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h8a2.4 2.4 0 0 1 1.704.706l3.588 3.588A2.4 2.4 0 0 1 20 8v12a2 2 0 0 1-2 2z M0 0M14 2v5a1 1 0 0 0 1 1h5 M0 0M10 9H8 M0 0M16 13H8 M0 0M16 17H8") }
    val FileCode by lazy { icon("M0 0M6 22a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h8a2.4 2.4 0 0 1 1.704.706l3.588 3.588A2.4 2.4 0 0 1 20 8v12a2 2 0 0 1-2 2z M0 0M14 2v5a1 1 0 0 0 1 1h5 M0 0M10 12.5 8 15l2 2.5 M0 0m14 12.5 2 2.5-2 2.5") }
    val FileImage by lazy { icon("M0 0M6 22a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h8a2.4 2.4 0 0 1 1.704.706l3.588 3.588A2.4 2.4 0 0 1 20 8v12a2 2 0 0 1-2 2z M0 0M14 2v5a1 1 0 0 0 1 1h5 M8 12a2 2 0 1 0 4 0a2 2 0 1 0 -4 0 M0 0m20 17-1.296-1.296a2.41 2.41 0 0 0-3.408 0L9 22") }
    val FileAudio by lazy { icon("M0 0M4 6.835V4a2 2 0 0 1 2-2h8a2.4 2.4 0 0 1 1.706.706l3.588 3.588A2.4 2.4 0 0 1 20 8v12a2 2 0 0 1-2 2h-.343 M0 0M14 2v5a1 1 0 0 0 1 1h5 M0 0M2 19a2 2 0 0 1 4 0v1a2 2 0 0 1-4 0v-4a6 6 0 0 1 12 0v4a2 2 0 0 1-4 0v-1a2 2 0 0 1 4 0") }
    val Upload by lazy { icon("M0 0M12 3v12 M0 0m17 8-5-5-5 5 M0 0M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4") }
    val Download by lazy { icon("M0 0M12 15V3 M0 0M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4 M0 0m7 10 5 5 5-5") }
    val Battery by lazy { icon("M0 0M10 14v-4 M0 0M22 14v-4 M0 0M6 14v-4 M4 6h12a2 2 0 0 1 2 2v8a2 2 0 0 1 -2 2h-12a2 2 0 0 1 -2 -2v-8a2 2 0 0 1 2 -2z") }
    val Charging by lazy { icon("M0 0m11 7-3 5h4l-3 5 M0 0M14.856 6H16a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2h-2.935 M0 0M22 14v-4 M0 0M5.14 18H4a2 2 0 0 1-2-2V8a2 2 0 0 1 2-2h2.936") }
    val Wifi by lazy { icon("M0 0M12 20h.01 M0 0M2 8.82a15 15 0 0 1 20 0 M0 0M5 12.859a10 10 0 0 1 14 0 M0 0M8.5 16.429a5 5 0 0 1 7 0") }
    val WifiOff by lazy { icon("M0 0M12 20h.01 M0 0M8.5 16.429a5 5 0 0 1 7 0 M0 0M5 12.859a10 10 0 0 1 5.17-2.69 M0 0M19 12.859a10 10 0 0 0-2.007-1.523 M0 0M2 8.82a15 15 0 0 1 4.177-2.643 M0 0M22 8.82a15 15 0 0 0-11.288-3.764 M0 0m2 2 20 20") }
    val Card by lazy { icon("M0 0M10 16h.01 M0 0M2.212 11.577a2 2 0 0 0-.212.896V18a2 2 0 0 0 2 2h16a2 2 0 0 0 2-2v-5.527a2 2 0 0 0-.212-.896L18.55 5.11A2 2 0 0 0 16.76 4H7.24a2 2 0 0 0-1.79 1.11z M0 0M21.946 12.013H2.054 M0 0M6 16h.01") }
    val Left by lazy { icon("M0 0m15 18-6-6 6-6") }
    val Right by lazy { icon("M0 0m9 18 6-6-6-6") }
    val Back by lazy { icon("M0 0m12 19-7-7 7-7 M0 0M19 12H5") }
    val More by lazy { icon("M11 12a1 1 0 1 0 2 0a1 1 0 1 0 -2 0 M11 5a1 1 0 1 0 2 0a1 1 0 1 0 -2 0 M11 19a1 1 0 1 0 2 0a1 1 0 1 0 -2 0") }
    val Camera by lazy { icon("M0 0M13.997 4a2 2 0 0 1 1.76 1.05l.486.9A2 2 0 0 0 18.003 7H20a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H4a2 2 0 0 1-2-2V9a2 2 0 0 1 2-2h1.997a2 2 0 0 0 1.759-1.048l.489-.904A2 2 0 0 1 10.004 4z M9 13a3 3 0 1 0 6 0a3 3 0 1 0 -6 0") }
    val Close by lazy { icon("M0 0M18 6 6 18 M0 0m6 6 12 12") }
    val Check by lazy { icon("M0 0M20 6 9 17l-5-5") }
    val Pencil by lazy { icon("M0 0M21.174 6.812a1 1 0 0 0-3.986-3.987L3.842 16.174a2 2 0 0 0-.5.83l-1.321 4.352a.5.5 0 0 0 .623.622l4.353-1.32a2 2 0 0 0 .83-.497z M0 0m15 5 4 4") }
    val Trash by lazy { icon("M0 0M10 11v6 M0 0M14 11v6 M0 0M19 6v14a2 2 0 0 1-2 2H7a2 2 0 0 1-2-2V6 M0 0M3 6h18 M0 0M8 6V4a2 2 0 0 1 2-2h4a2 2 0 0 1 2 2v2") }
    val Bluetooth by lazy { icon("M0 0m7 7 10 10-5 5V2l5 5L7 17") }
    val Send by lazy { icon("M0 0M22 12H6 M0 0M3.1 5.43a1 1 0 0 1 1.28-1.35l17 7a1 1 0 0 1 0 1.84l-17 7a1 1 0 0 1-1.28-1.35l2.5-5.28a3 3 0 0 0 0-2.58z") }
    val Clock by lazy { icon("M2 12a10 10 0 1 0 20 0a10 10 0 1 0 -20 0 M0 0M12 6v6l4 2") }
    val Share by lazy { icon("M15 5a3 3 0 1 0 6 0a3 3 0 1 0 -6 0 M3 12a3 3 0 1 0 6 0a3 3 0 1 0 -6 0 M15 19a3 3 0 1 0 6 0a3 3 0 1 0 -6 0 M8.59 13.51L15.42 17.49 M15.41 6.51L8.59 10.49") }
    val Alert by lazy { icon("M2 12a10 10 0 1 0 20 0a10 10 0 1 0 -20 0 M12 8L12 12 M12 16L12.01 16") }
}
