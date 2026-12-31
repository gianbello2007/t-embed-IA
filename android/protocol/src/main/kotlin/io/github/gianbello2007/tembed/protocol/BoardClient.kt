package io.github.gianbello2007.tembed.protocol

import java.io.InputStream
import java.util.concurrent.ConcurrentHashMap
import java.util.zip.CRC32
import kotlin.time.Duration
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Deferred
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.channels.ClosedReceiveChannelException
import kotlinx.coroutines.channels.ClosedSendChannelException
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull

/** Bytes to send that can be read again from the start (a resumed upload does). */
interface Source {
    val size: Long
    fun open(): InputStream
}

/** Tells one version of a file on the board from another. */
data class Stamp(val size: Long, val modified: Long)

/** Where a download goes.  Bytes come in order, from `at` on. */
interface Sink {
    val at: Long
    fun write(data: ByteArray)
}

/**
 * One connected board.  Every function may be called from any coroutine;
 * requests are numbered, so their answers never mix.
 */
class BoardClient private constructor(private val link: Link) {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    private val sending = Mutex()
    private val transferring = Mutex()
    private val waiting = ConcurrentHashMap<Int, Channel<Frame>>()
    private var nextId = 0
    private val ended = CompletableDeferred<Unit>()

    /** Completes when the connection ends, for whatever reason. */
    val closed: Deferred<Unit> get() = ended
    val alive: Boolean get() = !ended.isCompleted

    lateinit var info: BoardInfo
        private set

    private val _status = MutableStateFlow<BoardStatus?>(null)
    val status: StateFlow<BoardStatus?> = _status

    /** Round trip of the last ping, in milliseconds. */
    private val _latency = MutableStateFlow<Int?>(null)
    val latency: StateFlow<Int?> = _latency

    // The screen: pieces of the frame arriving, and who draws it.
    private var piece = ByteArray(0)
    private var pieceUsed = 0
    private var screen: ScreenCodec? = null
    @Volatile private var viewer: Viewer? = null
    private val drawn = Channel<Int>(Channel.CONFLATED)
    private val presses = Channel<Press>(Channel.UNLIMITED)

    private val parser = FrameParser(::handle)

    // ------------------------------------------------------------ connection

    private fun start() {
        scope.launch {
            try {
                for (bytes in link.incoming) {
                    parser.feed(bytes)
                    deliver()
                }
            } catch (_: LinkClosedException) {
                // Out of step: close() below ends it.
            } finally {
                close()
            }
        }
        scope.launch { for (sequence in drawn) attempt { send(Protocol.SCREEN_ACK, 0, byteArrayOf(sequence.toByte())) } }
        scope.launch {
            var held: Press? = null
            while (true) {
                val press = held ?: presses.receive()
                held = null
                // Turns made while the radio was busy go together, in order.
                var times = 1
                while (times < 24) {
                    val next = presses.tryReceive().getOrNull() ?: break
                    if (next != press) {
                        held = next
                        break
                    }
                    ++times
                }
                attempt { send(Protocol.INPUT, 0, byteArrayOf(press.code.toByte(), times.toByte())) }
            }
        }
    }

    private inline fun attempt(block: () -> Unit) {
        try {
            block()
        } catch (_: LinkClosedException) {
            close()
        }
    }

    fun close() {
        if (!ended.complete(Unit)) return
        link.close()
        for (channel in waiting.values) channel.close(LinkClosedException())
        scope.cancel()
    }

    /** Notices a board that went away without a word. */
    private fun watchOver() {
        scope.launch {
            while (true) {
                delay(PING_EVERY)
                try {
                    val started = System.nanoTime()
                    request(Protocol.PING, ByteArray(0), 10.seconds)
                    _latency.value = ((System.nanoTime() - started) / 1_000_000).toInt()
                } catch (_: LinkClosedException) {
                    close()
                }
            }
        }
    }

    // ---------------------------------------------------------------- frames

    private class Viewer(val id: Int, val show: ((ScreenCodec) -> Unit)?)

    // Answers wait here until the reader can hand them over, so a slow disk
    // slows the board down instead of filling the memory.
    private val arrived = ArrayDeque<Frame>()

    private fun handle(frame: Frame) {
        when {
            frame.type == Protocol.FRAME -> screenPiece(frame.payload)
            frame.type == Protocol.STATUS_IS && frame.id == 0 -> _status.value = BoardStatus.parse(frame.payload)
            frame.id != 0 -> {
                // From this answer on the pictures are for the new viewer.
                viewer?.takeIf { it.id == frame.id && frame.type == Protocol.OK }?.let {
                    pieceUsed = 0
                    screen = it.show?.let { ScreenCodec(info.width, info.height) }
                }
                arrived.addLast(frame)
            }
        }
    }

    private suspend fun deliver() {
        while (true) {
            val frame = arrived.removeFirstOrNull() ?: return
            try {
                waiting[frame.id]?.send(frame)
            } catch (_: CancellationException) {
                if (!alive) throw LinkClosedException()  // else only that request gave up
            } catch (_: ClosedSendChannelException) {
                // Likewise.
            }
        }
    }

    private suspend fun send(type: Int, id: Int, payload: ByteArray, from: Int = 0, to: Int = payload.size) {
        val frame = encodeFrame(type, id, payload, from, to)
        // A frame cut in the middle would put everything after it out of step.
        sending.withLock { withContext(NonCancellable) { link.send(frame) } }
    }

    /** A numbered request; the block reads its answers. */
    private suspend fun <T> exchange(room: Int = 16, block: suspend Exchange.() -> T): T {
        val channel = Channel<Frame>(room)
        val id = synchronized(waiting) {
            do nextId = nextId % 255 + 1 while (waiting.containsKey(nextId))
            waiting[nextId] = channel
            nextId
        }
        try {
            if (!alive) throw LinkClosedException()
            return Exchange(id, channel).block()
        } finally {
            waiting.remove(id)
            channel.cancel()
        }
    }

    private inner class Exchange(val id: Int, private val channel: Channel<Frame>) {
        suspend fun ask(type: Int, payload: ByteArray, from: Int = 0, to: Int = payload.size) = send(type, id, payload, from, to)

        suspend fun answer(timeout: Duration = ANSWER): Frame {
            val frame = withTimeoutOrNull(timeout) {
                try {
                    channel.receive()
                } catch (_: ClosedReceiveChannelException) {
                    throw LinkClosedException()
                }
            } ?: run {
                close()
                throw LinkClosedException("O T-Embed parou de responder.")
            }
            return frame.orThrow()
        }

        fun already(): Frame? = channel.tryReceive().getOrNull()?.orThrow()

        private fun Frame.orThrow(): Frame {
            if (type != Protocol.ERROR) return this
            val r = PayloadReader(payload)
            throw BoardException(BoardError.of(r.u8()), r.rest())
        }
    }

    private suspend fun request(type: Int, payload: ByteArray, timeout: Duration = ANSWER): Frame = exchange {
        ask(type, payload)
        answer(timeout)
    }

    // --------------------------------------------------------- remote control

    /** Goes at once and in order; there is no answer. */
    fun press(press: Press) {
        presses.trySend(press)
    }

    /** Writes in the text field open on the board; `done` also presses its OK. */
    suspend fun type(text: String, done: Boolean) {
        var rest = text
        do {
            val piece = rest.takeBytes(TEXT_ROOM)
            rest = rest.substring(piece.length)
            val last = rest.isEmpty()
            request(Protocol.TEXT, Payload().u8(if (done && last) Protocol.TEXT_DONE else 0).text(piece).build())
        } while (!last)
    }

    /**
     * Starts showing the screen of the board: `show` runs for every new
     * picture, and the board waits for it before it sends many more.
     */
    suspend fun watch(everyMs: Int = 30, show: (ScreenCodec) -> Unit) = watch(Viewer(0, show), everyMs.coerceIn(1, 255))

    suspend fun stopWatching() = watch(Viewer(0, null), 0)

    private suspend fun watch(who: Viewer, everyMs: Int) = exchange {
        viewer = Viewer(id, who.show)
        ask(Protocol.SCREEN, byteArrayOf(everyMs.toByte()))
        answer()
        Unit
    }

    private fun screenPiece(payload: ByteArray) {
        if (payload.size < 2) return
        val flags = payload[1].toInt()
        if (pieceUsed + payload.size > piece.size) piece = piece.copyOf(maxOf(2 * piece.size, pieceUsed + payload.size, 16384))
        payload.copyInto(piece, pieceUsed, 2)
        pieceUsed += payload.size - 2
        if (flags and Protocol.FRAME_LAST == 0) return
        val length = pieceUsed
        pieceUsed = 0
        val codec = screen ?: return
        if (!codec.decode(piece, length, flags and Protocol.FRAME_KEY != 0)) {
            throw LinkClosedException("A imagem da tela chegou com erro.")
        }
        viewer?.show?.invoke(codec)
        drawn.trySend(payload[0].toInt() and 0xFF)
    }

    suspend fun setClock(unixSeconds: Long) {
        request(Protocol.CLOCK, Payload().u32(unixSeconds).build())
    }

    /** Where to find the fast lane on the local network, for a few seconds. */
    suspend fun offerWifi(): WifiOffer = PayloadReader(request(Protocol.WIFI, ByteArray(0)).payload).run {
        WifiOffer(bytes(4), u16(), bytes(32))
    }

    // ----------------------------------------------------------------- files

    suspend fun list(path: String): List<Entry> = exchange(room = 64) {
        ask(Protocol.LIST, path.toByteArray())
        val out = ArrayList<Entry>()
        do {
            val r = PayloadReader(answer(20.seconds).payload)
            val last = r.u8() != 0
            while (r.left > 0) {
                val folder = r.u8() != 0
                val size = r.u32()
                val modified = r.u32()
                out += Entry(r.str8(), folder, size, modified)
            }
        } while (!last)
        out
    }

    suspend fun makeFolder(path: String) {
        request(Protocol.MAKE_FOLDER, path.toByteArray())
    }

    suspend fun rename(from: String, to: String) {
        request(Protocol.RENAME, Payload().str16(from).str16(to).build())
    }

    /** A folder goes with everything inside. */
    suspend fun delete(path: String) {
        request(Protocol.DELETE, path.toByteArray(), 120.seconds)
    }

    suspend fun space(): Space = PayloadReader(request(Protocol.SPACE, ByteArray(0), 20.seconds).payload).run { Space(u64(), u64()) }

    /**
     * Receives a file into `sink`, from where it is.  `begin` runs before
     * the first byte and may refuse by throwing.
     */
    suspend fun download(path: String, sink: Sink, begin: (Stamp) -> Unit = {}, progress: (Long) -> Unit = {}) = transfer {
        exchange(room = 64) {
            val from = sink.at
            ask(Protocol.GET, Payload().u32(from).text(path).build())
            val stamp = PayloadReader(answer().payload).run { Stamp(u32(), u32()) }
            val size = stamp.size
            begin(stamp)
            progress(from)
            val crc = CRC32()
            while (true) {
                val frame = answer(STALL)
                if (frame.type == Protocol.GET_END) {
                    if (PayloadReader(frame.payload).u32() != crc.value || sink.at != size) throw DamagedException()
                    break
                }
                crc.update(frame.payload)
                withContext(Dispatchers.IO) { sink.write(frame.payload) }
                progress(sink.at)
            }
        }
    }

    /**
     * Sends a file.  With the same `token` it goes on from what the board
     * already has.  Returns the path it was saved with.
     */
    suspend fun upload(token: Long, source: Source, mode: PutMode, path: String, progress: (Long) -> Unit): String = transfer {
        exchange(room = 64) exchange@{
            val size = source.size
            ask(Protocol.PUT, Payload().u32(token).u32(size).u8(mode.code).text(path).build())
            val ready = PayloadReader(answer(20.seconds).payload)
            val from = ready.u32()
            val window = ready.u32()
            val crc = CRC32()
            val buffer = ByteArray(link.chunk)
            var sent = 0L
            var confirmed = from
            progress(from)
            val input = withContext(Dispatchers.IO) { source.open() }
            try {
                while (sent < size) {
                    val want = minOf(buffer.size.toLong(), size - sent, if (sent < from) from - sent else Long.MAX_VALUE).toInt()
                    val n = withContext(Dispatchers.IO) { input.readNBytes(buffer, want) }
                    if (n < want) throw java.io.IOException("O arquivo mudou no celular durante o envio.")
                    crc.update(buffer, 0, n)
                    if (sent >= from) {
                        while (sent + n - confirmed > window) confirmed = answer(STALL).received()
                        ask(Protocol.PUT_DATA, buffer, 0, n)
                        while (true) confirmed = already()?.received() ?: break
                        progress(confirmed)
                    }
                    sent += n
                }
            } finally {
                withContext(NonCancellable + Dispatchers.IO) { runCatching { input.close() } }
            }
            ask(Protocol.PUT_END, Payload().u32(crc.value).build())
            while (true) {
                val frame = answer(STALL)
                if (frame.type == Protocol.PUT_DONE) return@exchange PayloadReader(frame.payload).rest()
                progress(frame.received())
            }
            error("unreachable")
        }
    }

    private fun Frame.received() = PayloadReader(payload).u32()

    /** One file at a time; giving up in the middle tells the board. */
    private suspend fun <T> transfer(block: suspend () -> T): T = transferring.withLock {
        try {
            block()
        } catch (e: Throwable) {
            if (e !is LinkClosedException && e !is BoardException && alive) {
                withContext(NonCancellable) {
                    try {
                        send(Protocol.CANCEL, 0, ByteArray(0))
                    } catch (_: LinkClosedException) {
                        close()
                    }
                }
            }
            throw e
        }
    }

    companion object {
        private val ANSWER = 12.seconds
        private val STALL = 25.seconds
        private val PING_EVERY = 3000.milliseconds
        private const val TEXT_ROOM = 900

        /** Introduces the phone and learns about the board. */
        suspend fun connect(link: Link, phoneName: String): BoardClient {
            val client = BoardClient(link)
            client.start()
            try {
                val hello = Payload().u8(Protocol.VERSION).str8(phoneName, 32).build()
                client.info = BoardInfo.parse(client.request(Protocol.HELLO, hello).payload)
            } catch (e: Throwable) {
                client.close()
                throw e
            }
            client.watchOver()
            return client
        }
    }
}

/** The longest start of the text with at most `most` bytes in UTF-8. */
internal fun String.takeBytes(most: Int): String {
    var bytes = 0
    var i = 0
    while (i < length) {
        val point = codePointAt(i)
        bytes += when {
            point < 0x80 -> 1
            point < 0x800 -> 2
            point < 0x10000 -> 3
            else -> 4
        }
        if (bytes > most) break
        i += Character.charCount(point)
    }
    return substring(0, i)
}

/** InputStream.readNBytes is not in Android below 33. */
internal fun InputStream.readNBytes(out: ByteArray, want: Int): Int {
    var at = 0
    while (at < want) {
        val n = read(out, at, want - at)
        if (n < 0) break
        at += n
    }
    return at
}
