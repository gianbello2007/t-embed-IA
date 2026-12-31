package io.github.gianbello2007.tembed.protocol

import java.io.ByteArrayOutputStream
import java.io.IOException

/**
 * What the board and the phone say to each other: the mirror of
 * include/phone/Protocol.h.
 *
 * A frame is `type u8 | id u8 | length u16 | payload`, little endian.
 */
object Protocol {
    const val VERSION = 1
    const val HEADER = 4
    const val MAX_PAYLOAD = 4096
    const val MAX_PATH = 255

    // Phone -> board.
    const val HELLO = 0x01
    const val PING = 0x02
    const val STATUS = 0x03
    const val INPUT = 0x04
    const val TEXT = 0x05
    const val CLOCK = 0x06
    const val WIFI = 0x07
    const val SCREEN = 0x08
    const val SCREEN_ACK = 0x09
    const val LIST = 0x10
    const val MAKE_FOLDER = 0x12
    const val RENAME = 0x13
    const val DELETE = 0x14
    const val SPACE = 0x18
    const val GET = 0x20
    const val PUT = 0x21
    const val PUT_DATA = 0x22
    const val PUT_END = 0x23
    const val CANCEL = 0x24

    // Board -> phone.
    const val INFO = 0x81
    const val PONG = 0x82
    const val STATUS_IS = 0x83
    const val WIFI_IS = 0x87
    const val FRAME = 0x88
    const val ENTRIES = 0x90
    const val SPACE_IS = 0x98
    const val GET_START = 0xA0
    const val GET_DATA = 0xA1
    const val GET_END = 0xA2
    const val PUT_READY = 0xA3
    const val PUT_ACK = 0xA4
    const val PUT_DONE = 0xA5
    const val OK = 0xFE
    const val ERROR = 0xFF

    const val TEXT_DONE = 1
    const val FRAME_KEY = 1
    const val FRAME_LAST = 2

    /** Bluetooth: one service, one characteristic each way. */
    const val SERVICE = "7e3b0001-5d1c-4c5a-9f27-2a6d9c1e7b10"
    const val TO_BOARD = "7e3b0002-5d1c-4c5a-9f27-2a6d9c1e7b10"
    const val TO_PHONE = "7e3b0003-5d1c-4c5a-9f27-2a6d9c1e7b10"
}

/** What the encoder and the buttons of the board can do (InputEventType). */
enum class Press(val code: Int) {
    TURN_RIGHT(0),
    TURN_LEFT(1),
    CLICK(2),
    HOLD(3),
    BACK(4),
    BACK_HOLD(5),
}

enum class PutMode(val code: Int) { NEW(0), REPLACE(1), KEEP_BOTH(2) }

enum class BoardError(val code: Int) {
    BAD_REQUEST(1),
    NOT_FOUND(2),
    EXISTS(3),
    NO_CARD(4),
    DENIED(5),
    STORAGE(6),
    NO_KEYBOARD(7),
    NO_WIFI(8),
    DAMAGED(9),
    BUSY(10),
    UNKNOWN(0);

    companion object {
        fun of(code: Int) = entries.firstOrNull { it.code == code } ?: UNKNOWN
    }
}

/** The board said no; `message` is its reason, in Portuguese. */
class BoardException(val error: BoardError, message: String) : IOException(message)

/** The connection ended. */
class LinkClosedException(message: String = "A conexão caiu.", cause: Throwable? = null) : IOException(message, cause)

/** The bytes that arrived are not the ones that were sent. */
class DamagedException(message: String = "O arquivo chegou com erro.") : IOException(message)

class Frame(val type: Int, val id: Int, val payload: ByteArray)

/** Puts frames back together from pieces of any size. */
class FrameParser(private val onFrame: (Frame) -> Unit) {
    private val header = ByteArray(Protocol.HEADER)
    private var headerUsed = 0
    private var payload = ByteArray(0)
    private var payloadUsed = 0

    fun feed(data: ByteArray, from: Int = 0, to: Int = data.size) {
        var at = from
        while (at < to) {
            if (headerUsed < header.size) {
                header[headerUsed++] = data[at++]
                if (headerUsed < header.size) continue
                val length = header.u16(2)
                if (length > Protocol.MAX_PAYLOAD) throw LinkClosedException("Dados fora de ordem na conexão.")
                payload = ByteArray(length)
                payloadUsed = 0
            } else {
                val n = minOf(to - at, payload.size - payloadUsed)
                data.copyInto(payload, payloadUsed, at, at + n)
                payloadUsed += n
                at += n
            }
            if (payloadUsed == payload.size) {
                headerUsed = 0
                val frame = Frame(header[0].toInt() and 0xFF, header[1].toInt() and 0xFF, payload)
                payload = ByteArray(0)
                payloadUsed = 0
                onFrame(frame)
            }
        }
    }
}

/** Builds a payload. */
class Payload {
    private val out = ByteArrayOutputStream()

    fun u8(v: Int) = apply { out.write(v) }
    fun u16(v: Int) = u8(v).u8(v shr 8)
    fun u32(v: Long) = u16(v.toInt()).u16((v shr 16).toInt())
    fun bytes(data: ByteArray, from: Int = 0, to: Int = data.size) = apply { out.write(data, from, to - from) }
    fun text(s: String) = bytes(s.toByteArray())
    fun str16(s: String): Payload {
        val bytes = s.toByteArray()
        return u16(bytes.size).bytes(bytes)
    }

    /** Cut to `most` bytes, never in the middle of a character. */
    fun str8(s: String, most: Int = 255): Payload {
        val bytes = s.toByteArray()
        var n = minOf(bytes.size, most)
        while (n < bytes.size && n > 0 && (bytes[n].toInt() and 0xC0) == 0x80) --n
        return u8(n).bytes(bytes, 0, n)
    }

    fun build(): ByteArray = out.toByteArray()
}

/** Reads a payload; what is not there reads as zero. */
class PayloadReader(private val data: ByteArray) {
    private var at = 0
    val left get() = data.size - at

    fun u8(): Int = if (at < data.size) data[at++].toInt() and 0xFF else 0
    fun i8(): Int = u8().toByte().toInt()
    fun u16(): Int = u8() or (u8() shl 8)
    fun i16(): Int = u16().toShort().toInt()
    fun u32(): Long = u16().toLong() or (u16().toLong() shl 16)
    fun u64(): Long = u32() or (u32() shl 32)
    fun bytes(n: Int): ByteArray {
        val end = minOf(data.size, at + n)
        return data.copyOfRange(at, end).also { at = end }
    }

    fun str8(): String = String(bytes(u8()))
    fun rest(): String = String(bytes(left))
}

internal fun ByteArray.u16(at: Int): Int = (this[at].toInt() and 0xFF) or ((this[at + 1].toInt() and 0xFF) shl 8)

fun encodeFrame(type: Int, id: Int, payload: ByteArray, from: Int = 0, to: Int = payload.size): ByteArray {
    val size = to - from
    require(size <= Protocol.MAX_PAYLOAD)
    val out = ByteArray(Protocol.HEADER + size)
    out[0] = type.toByte()
    out[1] = id.toByte()
    out[2] = size.toByte()
    out[3] = (size shr 8).toByte()
    payload.copyInto(out, Protocol.HEADER, from, to)
    return out
}

data class BoardInfo(val version: Int, val width: Int, val height: Int, val firmware: String, val name: String) {
    companion object {
        fun parse(payload: ByteArray) = PayloadReader(payload).run { BoardInfo(u8(), u16(), u16(), str8(), str8()) }
    }
}

data class BoardStatus(
    val card: Boolean,
    val charging: Boolean,
    val wifi: Boolean,
    /** A text field is open on the board. */
    val keyboard: Boolean,
    val thinking: Boolean,
    val battery: Int?,
    val rssi: Int,
    val millivolts: Int,
    val milliamps: Int,
    val celsius: Float,
    /** To empty, or to full while charging. */
    val minutesLeft: Int?,
    val uptimeSeconds: Long,
    val freeMemory: Long,
    val screen: String,
    val network: String,
    val ip: String,
) {
    companion object {
        fun parse(payload: ByteArray): BoardStatus = PayloadReader(payload).run {
            val flags = u8()
            BoardStatus(
                card = flags and 1 != 0,
                charging = flags and 2 != 0,
                wifi = flags and 4 != 0,
                keyboard = flags and 8 != 0,
                thinking = flags and 16 != 0,
                battery = u8().takeIf { it <= 100 },
                rssi = i8(),
                millivolts = u16(),
                milliamps = i16(),
                celsius = i16() / 10f,
                minutesLeft = u16().takeIf { it != 0xFFFF },
                uptimeSeconds = u32(),
                freeMemory = u32(),
                screen = str8(),
                network = str8(),
                ip = str8(),
            )
        }
    }
}

data class Entry(val name: String, val folder: Boolean, val size: Long, val modified: Long)

data class Space(val total: Long, val free: Long)

class WifiOffer(val ip: ByteArray, val port: Int, val key: ByteArray)
