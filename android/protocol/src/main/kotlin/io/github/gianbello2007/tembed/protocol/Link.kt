package io.github.gianbello2007.tembed.protocol

import java.io.InputStream
import java.net.Socket
import java.security.GeneralSecurityException
import javax.crypto.Cipher
import javax.crypto.spec.GCMParameterSpec
import javax.crypto.spec.SecretKeySpec
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.channels.ReceiveChannel
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/** A connection with the board: bytes whole and in order, or it ends. */
interface Link {
    /** What arrives.  It closes when the connection ends. */
    val incoming: ReceiveChannel<ByteArray>

    /** File bytes per frame that travel best. */
    val chunk: Int

    /** Waits for room.  Throws LinkClosedException. */
    suspend fun send(bytes: ByteArray)

    fun close()
}

/** Bluetooth packets, `counter u8 | bytes`: a missing one is noticed. */
class PacketWriter {
    private var counter = 0

    /** Cuts `bytes` in packets of at most `size` bytes. */
    fun cut(bytes: ByteArray, size: Int): List<ByteArray> {
        val out = ArrayList<ByteArray>(bytes.size / (size - 1) + 1)
        var at = 0
        while (at < bytes.size) {
            val n = minOf(bytes.size - at, size - 1)
            val packet = ByteArray(n + 1)
            packet[0] = counter.toByte()
            counter = counter + 1 and 0xFF
            bytes.copyInto(packet, 1, at, at + n)
            out += packet
            at += n
        }
        return out
    }
}

class PacketReader {
    private var expected = 0

    /** The bytes of a packet, or null when one before it was lost. */
    fun open(packet: ByteArray): ByteArray? {
        if (packet.size < 2 || (packet[0].toInt() and 0xFF) != expected) return null
        expected = expected + 1 and 0xFF
        return packet.copyOfRange(1, packet.size)
    }
}

/** File bytes that fill two Bluetooth packets of `packet` bytes, header and counters included. */
fun bluetoothChunk(packet: Int): Int = (2 * (packet - 1) - Protocol.HEADER).coerceIn(20, 1024)

/** A TCP connection as it is (the simulator in place of the Bluetooth). */
class PlainLink(private val socket: Socket, override val chunk: Int = 984) : SocketLink(socket) {
    override fun receiveOne(input: InputStream): ByteArray? {
        val buffer = ByteArray(8192)
        val n = input.read(buffer)
        return if (n < 0) null else buffer.copyOf(n)
    }

    override fun wrap(bytes: ByteArray, from: Int, to: Int): ByteArray = bytes.copyOfRange(from, to)

    init {
        start()
    }
}

/**
 * The fast lane for files, on the local network: records of AES-256-GCM with
 * the key that came over Bluetooth (include/phone/WifiLink.h).
 */
class FastLink(socket: Socket, key: ByteArray) : SocketLink(socket) {
    override val chunk = RECORD - Protocol.HEADER
    private val key = SecretKeySpec(key, "AES")
    private val sealer = Cipher.getInstance(CIPHER)
    private val opener = Cipher.getInstance(CIPHER)
    private var sent = 0
    private var received = 0

    override fun receiveOne(input: InputStream): ByteArray? {
        val header = ByteArray(2)
        if (!input.fill(header)) return null
        val length = header.u16(0)
        if (length <= TAG || length > RECORD + TAG) return null
        val sealed = ByteArray(length)
        if (!input.fill(sealed)) return null
        opener.init(Cipher.DECRYPT_MODE, key, GCMParameterSpec(8 * TAG, nonce(FROM_BOARD, received++)))
        return try {
            opener.doFinal(sealed)
        } catch (_: GeneralSecurityException) {
            null
        }
    }

    override fun wrap(bytes: ByteArray, from: Int, to: Int): ByteArray {
        sealer.init(Cipher.ENCRYPT_MODE, key, GCMParameterSpec(8 * TAG, nonce(FROM_PHONE, sent++)))
        val length = to - from + TAG
        val out = ByteArray(2 + length)
        out[0] = length.toByte()
        out[1] = (length shr 8).toByte()
        sealer.doFinal(bytes, from, to - from, out, 2)
        return out
    }

    init {
        start()
    }

    private companion object {
        const val CIPHER = "AES/GCM/NoPadding"
        const val TAG = 16
        const val FROM_PHONE = 1
        const val FROM_BOARD = 2

        fun nonce(direction: Int, counter: Int) = ByteArray(12).also {
            it[0] = direction.toByte()
            for (i in 0 until 4) it[8 + i] = (counter ushr 8 * i).toByte()
        }

        fun InputStream.fill(out: ByteArray): Boolean {
            var at = 0
            while (at < out.size) {
                val n = read(out, at, out.size - at)
                if (n < 0) return false
                at += n
            }
            return true
        }
    }
}

abstract class SocketLink(private val socket: Socket) : Link {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val arrived = Channel<ByteArray>(64)
    private val sending = Mutex()
    override val incoming: ReceiveChannel<ByteArray> get() = arrived

    /** The next bytes, or null at the end. */
    protected abstract fun receiveOne(input: InputStream): ByteArray?
    protected abstract fun wrap(bytes: ByteArray, from: Int, to: Int): ByteArray

    protected fun start() {
        socket.tcpNoDelay = true
        scope.launch {
            try {
                val input = socket.getInputStream().buffered(16384)
                while (true) arrived.send(receiveOne(input) ?: break)
            } catch (_: java.io.IOException) {
                // The end of the connection, told by closing the channel.
            } finally {
                close()
            }
        }
    }

    override suspend fun send(bytes: ByteArray) = sending.withLock {
        withContext(Dispatchers.IO) {
            try {
                val output = socket.getOutputStream()
                var at = 0
                while (at < bytes.size) {
                    val n = minOf(RECORD, bytes.size - at)
                    output.write(wrap(bytes, at, at + n))
                    at += n
                }
            } catch (e: java.io.IOException) {
                close()
                throw LinkClosedException(cause = e)
            }
        }
    }

    override fun close() {
        arrived.close()
        runCatching { socket.close() }
        scope.cancel()
    }

    protected companion object {
        const val RECORD = 4096
    }
}
