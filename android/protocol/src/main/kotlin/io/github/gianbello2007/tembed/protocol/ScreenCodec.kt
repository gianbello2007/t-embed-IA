package io.github.gianbello2007.tembed.protocol

/**
 * The picture on the board, kept up to date by what arrives.  The mirror of
 * src/phone/ScreenCodec.cpp; pixels are plain RGB565, line by line.
 */
class ScreenCodec(val width: Int, val height: Int) {
    val pixels = ShortArray(width * height)
    private val table = ShortArray(64)

    /** Applies one frame.  `key`: it starts from a black screen.  False: it is damaged. */
    fun decode(data: ByteArray, length: Int, key: Boolean): Boolean {
        if (key) pixels.fill(0)
        table.fill(0)
        val total = pixels.size
        var last: Short = 0
        var i = 0
        var at = 0
        while (at < length) {
            val op = data[at++].toInt() and 0xFF
            var count = 1
            val kind: Int
            when {
                op < TABLE -> {
                    count = (op and 0x3F) + 1
                    kind = op and 0x40
                }
                op < UP -> kind = TABLE
                op < LONG_SKIP -> {
                    count = (op and 0x1F) + 1
                    kind = UP
                }
                op <= COLOR -> {
                    if (length - at < 2) return false
                    if (op != COLOR) count = data.u16(at)
                    at += 2
                    kind = when (op) {
                        LONG_SKIP -> SKIP
                        LONG_RUN -> RUN
                        LONG_UP -> UP
                        else -> COLOR
                    }
                }
                else -> return false
            }
            if (count < 1 || count > total - i) return false
            when (kind) {
                SKIP -> Unit
                RUN -> pixels.fill(last, i, i + count)
                // One by one: the source may overlap what is being written.
                UP -> {
                    if (i < width) return false
                    for (n in i until i + count) pixels[n] = pixels[n - width]
                }
                TABLE -> pixels[i] = table[op and 0x3F]
                else -> {
                    val high = data[at - 2].toInt() and 0xFF
                    val low = data[at - 1].toInt() and 0xFF
                    val color = (high shl 8 or low).toShort()
                    pixels[i] = color
                    table[slot(high, low)] = color
                }
            }
            i += count
            last = pixels[i - 1]
        }
        return true
    }

    private fun slot(high: Int, low: Int) = (((low shl 8) or high) * 0x9E37 and 0xFFFF) ushr 10

    private companion object {
        const val SKIP = 0x00
        const val RUN = 0x40
        const val TABLE = 0x80
        const val UP = 0xC0
        const val LONG_SKIP = 0xE0
        const val LONG_RUN = 0xE1
        const val LONG_UP = 0xE2
        const val COLOR = 0xE3
    }
}
