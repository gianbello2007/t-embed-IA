package io.github.gianbello2007.tembed.protocol

import java.io.IOException
import java.util.concurrent.ThreadLocalRandom
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.minutes
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.filterNotNull
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull
import kotlinx.coroutines.currentCoroutineContext

/** A download's destination that can start over and that knows when it is whole. */
interface Target : Sink {
    fun reset()

    /** Everything arrived and was checked. */
    fun finish()

    /** It will not be finished. */
    fun discard()
}

data class Transfer(
    val id: Int,
    val name: String,
    val toBoard: Boolean,
    val size: Long,
    val done: Long = 0,
    val bytesPerSecond: Long = 0,
    /** Going over the local network. */
    val fast: Boolean = false,
    val state: State = State.WAITING,
    val error: String? = null,
    /** Where it ended up on the board. */
    val path: String? = null,
) {
    enum class State { WAITING, MOVING, RECONNECTING, DONE, FAILED, CANCELLED }

    val finished get() = state == State.DONE || state == State.FAILED || state == State.CANCELLED
}

/**
 * The queue of files.  It picks the way (the local network for what is
 * large, Bluetooth for the rest), and goes on from where it was when a
 * connection drops.
 *
 * `boards` is the board connected now; `openLan` connects to an address on
 * the Wi-Fi of the phone, or gives null when it cannot be reached.
 */
class Transfers(
    private val scope: CoroutineScope,
    private val boards: StateFlow<BoardClient?>,
    private val phoneName: String,
    private val openLan: suspend (WifiOffer) -> Link?,
) {
    private sealed class Work {
        class Up(val source: Source, val mode: PutMode, val path: String) : Work()
        class Down(val path: String, val target: Target) : Work()
    }

    private val _items = MutableStateFlow<List<Transfer>>(emptyList())
    val items: StateFlow<List<Transfer>> = _items

    private val works = HashMap<Int, Work>()
    private var nextId = 0
    private var worker: Job? = null
    private var moving: Pair<Int, Job>? = null

    private var lane: BoardClient? = null
    private var laneFailures = 0
    private var laneFailedFor: BoardClient? = null

    fun upload(source: Source, mode: PutMode, path: String): Int =
        add(Work.Up(source, mode, path), path.substringAfterLast('/'), true, source.size)

    fun download(path: String, size: Long, target: Target): Int =
        add(Work.Down(path, target), path.substringAfterLast('/'), false, size)

    @Synchronized
    private fun add(work: Work, name: String, toBoard: Boolean, size: Long): Int {
        val id = ++nextId
        works[id] = work
        _items.update { it + Transfer(id, name, toBoard, size) }
        if (worker?.isActive != true) worker = scope.launch { run() }
        return id
    }

    @Synchronized
    fun cancel(id: Int) {
        val now = moving
        if (now?.first == id) {
            now.second.cancel()
        } else if (_items.value.any { it.id == id && !it.finished }) {
            forget(id)
            change(id) { it.copy(state = Transfer.State.CANCELLED, bytesPerSecond = 0) }
        }
    }

    fun clearFinished() = _items.update { all -> all.filterNot { it.finished } }

    @Synchronized
    private fun forget(id: Int) {
        (works.remove(id) as? Work.Down)?.target?.discard()
    }

    private fun change(id: Int, how: (Transfer) -> Transfer) = _items.update { all -> all.map { if (it.id == id) how(it) else it } }

    /** The next file, or null after which a new worker is needed. */
    @Synchronized
    private fun next(): Transfer? {
        val item = _items.value.firstOrNull { it.state == Transfer.State.WAITING }
        if (item == null) worker = null
        return item
    }

    private suspend fun run() {
        while (true) {
            val item = next() ?: break
            val work = synchronized(this) { works[item.id] } ?: continue
            val job = scope.launch(start = kotlinx.coroutines.CoroutineStart.LAZY) { move(item, work) }
            synchronized(this) { moving = item.id to job }
            job.start()
            job.join()
            synchronized(this) { moving = null }
            if (_items.value.any { it.id == item.id && !it.finished }) {
                // Cancelled by the person (or before it began).
                forget(item.id)
                change(item.id) { it.copy(state = Transfer.State.CANCELLED, bytesPerSecond = 0) }
            }
            synchronized(this) { works.remove(item.id) }
        }
        lane?.close()
        lane = null
    }

    private suspend fun move(item: Transfer, work: Work) {
        val id = item.id
        var token = newToken()
        var stamp: Stamp? = null
        var best = -1L
        var idle = 0  // tries in a row that moved nothing
        var damaged = 0
        val meter = Meter()
        fun progress(done: Long) {
            if (done > best) {
                best = done
                idle = 0
            }
            meter.add(done)?.let { speed -> change(id) { it.copy(done = done, bytesPerSecond = speed) } }
        }
        fun fail(why: String?) {
            forget(id)
            change(id) { it.copy(state = Transfer.State.FAILED, error = why ?: "Não deu certo.", bytesPerSecond = 0) }
        }
        while (true) {
            val main = withTimeoutOrNull(BACK_IN) { boards.filterNotNull().first { it.alive } }
                ?: return fail("O T-Embed não voltou. Aproxime o celular e tente de novo.")
            val fast = fastLane(main, item.size - maxOf(best, 0))
            val client = fast ?: main
            meter.restart()
            change(id) { it.copy(state = Transfer.State.MOVING, fast = fast != null) }
            try {
                val path = when (work) {
                    is Work.Up -> client.upload(token, work.source, work.mode, work.path, ::progress)
                    is Work.Down -> {
                        client.download(
                            work.path,
                            work.target,
                            begin = {
                                if (stamp != null && stamp != it && work.target.at > 0) throw ChangedException()
                                stamp = it
                                change(id) { t -> t.copy(size = it.size) }
                            },
                            progress = ::progress,
                        )
                        work.target.finish()
                        work.path
                    }
                }
                change(id) { it.copy(state = Transfer.State.DONE, done = it.size, bytesPerSecond = 0, path = path) }
                return
            } catch (_: LinkClosedException) {
                if (client === fast) {
                    dropLane(main)
                } else {
                    change(id) { it.copy(state = Transfer.State.RECONNECTING, bytesPerSecond = 0) }
                    // Whoever watches the connection clears `boards` in a moment.
                    delay(200.milliseconds)
                }
                if (++idle > 8) return fail("A conexão caiu muitas vezes seguidas.")
            } catch (e: BoardException) {
                // The board may still think the connection that dropped is there.
                if (e.error != BoardError.BUSY || ++idle > 40) return fail(e.message)
                delay(1000.milliseconds)
            } catch (_: ChangedException) {
                (work as Work.Down).target.reset()
                best = -1
            } catch (e: DamagedException) {
                if (++damaged > 2) return fail(e.message)
                token = newToken()
                (work as? Work.Down)?.target?.reset()
                best = -1
            } catch (e: IOException) {
                return fail(e.message)
            } catch (e: SecurityException) {
                // The app that owns the file took the permission back.
                return fail("O celular não deixou ler o arquivo.")
            }
            currentCoroutineContext().ensureActive()
        }
    }

    /** The local network, when there is enough to send to be worth it. */
    private suspend fun fastLane(main: BoardClient, left: Long): BoardClient? {
        lane?.let { if (it.alive) return it }
        lane = null
        val all = left + _items.value.filter { it.state == Transfer.State.WAITING }.sumOf { it.size }
        if (all < WORTH_IT || main.status.value?.wifi != true) return null
        if (laneFailedFor === main && laneFailures >= 2) return null
        lane = try {
            openLan(main.offerWifi())?.let { BoardClient.connect(it, phoneName) }
        } catch (e: IOException) {
            if (e is LinkClosedException && !main.alive) return null
            null
        }
        if (lane == null) {
            // Networks that keep their guests apart do it every time.
            laneFailedFor = main
            laneFailures = 2
        }
        return lane
    }

    private fun dropLane(main: BoardClient) {
        lane?.close()
        lane = null
        laneFailures = if (laneFailedFor === main) laneFailures + 1 else 1
        laneFailedFor = main
    }

    private class ChangedException : IOException("O arquivo mudou no T-Embed.")

    /** Speed over the last couple of seconds, a few times per second. */
    private class Meter {
        private val points = ArrayDeque<Pair<Long, Long>>()
        private var told = 0L

        fun restart() {
            points.clear()
            told = 0
        }

        fun add(done: Long): Long? {
            val now = System.nanoTime() / 1_000_000
            if (points.isNotEmpty() && now - told < 100) return null
            told = now
            points.addLast(now to done)
            while (points.size > 2 && now - points.first().first > 2500) points.removeFirst()
            val (since, from) = points.first()
            return if (now - since < 200) 0 else maxOf(0, (done - from) * 1000 / (now - since))
        }
    }

    private companion object {
        const val WORTH_IT = 200_000L
        val BACK_IN = 2.minutes

        fun newToken() = ThreadLocalRandom.current().nextLong(1, 0xFFFF_FFFFL)
    }
}
