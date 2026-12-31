package io.github.gianbello2007.tembed.protocol

import java.io.File
import java.net.InetAddress
import java.net.Socket
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicReference
import kotlin.random.Random
import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertFalse
import kotlin.test.assertNotNull
import kotlin.test.assertTrue
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withTimeout

/** The client of the app against the firmware's own code. */
class BoardTest {
    private class Bytes(val data: ByteArray) : Source {
        override val size get() = data.size.toLong()
        override fun open() = data.inputStream()
    }

    /** Read as slowly as a radio sends, so there is a middle to stop at. */
    private class Slow(val data: ByteArray) : Source {
        override val size get() = data.size.toLong()
        override fun open() = object : java.io.FilterInputStream(data.inputStream()) {
            override fun read(b: ByteArray, off: Int, len: Int): Int {
                Thread.sleep(1)
                return super.read(b, off, len)
            }
        }
    }

    private class Memory : Target {
        val out = java.io.ByteArrayOutputStream()
        var finished = false
        var discarded = false
        override val at get() = out.size().toLong()
        override fun write(data: ByteArray) = out.write(data)
        override fun reset() = out.reset()
        override fun finish() { finished = true }
        override fun discard() { discarded = true }
    }

    private fun lan(offer: WifiOffer) = FastLink(Socket(InetAddress.getByAddress(offer.ip), offer.port), offer.key)

    private fun run(bytesPerSecond: Int = 0, block: suspend CoroutineScope.(Simulator, BoardClient) -> Unit) =
        Simulator(bytesPerSecond).use { sim ->
            runBlocking(Dispatchers.Default) {
                withTimeout(60_000) {
                    val client = BoardClient.connect(PlainLink(sim.socket()), "Teste")
                    block(sim, client)
                    client.close()
                }
            }
        }

    @Test
    fun `conhece a placa`() = run { _, board ->
        assertEquals(Protocol.VERSION, board.info.version)
        assertEquals(320, board.info.width)
        assertEquals(170, board.info.height)
        val status = withTimeout(5000) { board.status.first { it != null } }
        assertNotNull(status)
        assertTrue(status.card)
        assertTrue(status.wifi)
        assertEquals("127.0.0.1", status.ip)
        assertFalse(status.keyboard)
        withTimeout(8000) { assertNotNull(board.latency.first { it != null }) }
    }

    @Test
    fun `mostra a tela e obedece ao encoder`() = run { _, board ->
        val shown = AtomicReference<ShortArray>()
        val frames = AtomicInteger()
        board.watch { codec ->
            shown.set(codec.pixels.copyOf())
            frames.incrementAndGet()
        }
        withTimeout(5000) { while (frames.get() == 0) delay(10) }
        delay(4000) // "Celular conectado" leaves the screen
        val home = shown.get()
        assertTrue(home.toSet().size > 30, "a tela tem desenho")
        board.press(Press.TURN_RIGHT)
        board.press(Press.TURN_RIGHT)
        delay(900)
        assertFalse(home.contentEquals(shown.get()), "girar muda a tela")
        board.press(Press.TURN_LEFT)
        board.press(Press.TURN_LEFT)
        delay(900)
        // The clock and the mascot move by themselves, the rest came back.
        val back = shown.get()
        val different = home.indices.count { home[it] != back[it] }
        assertTrue(different < home.size / 20, "$different pontos diferentes")
        // The picture kept by differences is the same as one sent whole.
        board.stopWatching()
        val whole = AtomicReference<ShortArray>()
        board.watch { codec -> whole.compareAndSet(null, codec.pixels.copyOf()) }
        withTimeout(5000) { while (whole.get() == null) delay(10) }
        val apart = back.indices.count { back[it] != whole.get()[it] }
        assertTrue(apart < home.size / 50, "$apart pontos diferentes da tela inteira")
        System.getenv("TEMBED_SHOT")?.let { savePpm(File(it), whole.get()) }
    }

    @Test
    fun `escreve no campo aberto`() = run { _, board ->
        val refused = assertFailsWith<BoardException> { board.type("oi", false) }
        assertEquals(BoardError.NO_KEYBOARD, refused.error)
        val shown = AtomicReference<ShortArray>()
        board.watch { shown.set(it.pixels.copyOf()) }
        val home = board.status.first { it != null }?.screen
        board.press(Press.CLICK) // the Chat, the first app
        withTimeout(5000) { println("Tela aberta: " + board.status.first { it?.screen != home }?.screen) }
        delay(500)
        board.press(Press.CLICK) // a new conversation
        delay(500)
        board.press(Press.CLICK) // the message box
        withTimeout(5000) { board.status.first { it?.keyboard == true } }
        board.type("Olá, tudo bem? Respondendo pelo celular. ", false)
        board.type("Até já.", false)
        delay(800)
        System.getenv("TEMBED_SHOT")?.let { savePpm(File("$it.teclado.ppm"), shown.get()) }
    }

    @Test
    fun `cuida dos arquivos`() = run { sim, board ->
        board.makeFolder("/Viagem à praia")
        assertTrue(board.list("/").any { it.name == "Viagem à praia" && it.folder })
        val text = "Olá, praia ☀\n".toByteArray()
        assertEquals("/Viagem à praia/nota.txt", board.upload(7, Bytes(text), PutMode.NEW, "/Viagem à praia/nota.txt") {})
        assertContentEquals(text, File(sim.card, "Viagem à praia/nota.txt").readBytes())
        assertEquals(
            BoardError.EXISTS,
            assertFailsWith<BoardException> { board.upload(8, Bytes(text), PutMode.NEW, "/Viagem à praia/nota.txt") {} }.error,
        )
        assertEquals(
            "/Viagem à praia/nota (2).txt",
            board.upload(9, Bytes(text), PutMode.KEEP_BOTH, "/Viagem à praia/nota.txt") {},
        )
        board.upload(10, Bytes(ByteArray(0)), PutMode.REPLACE, "/Viagem à praia/nota (2).txt") {}
        assertEquals(0, File(sim.card, "Viagem à praia/nota (2).txt").length())
        board.rename("/Viagem à praia/nota.txt", "/Viagem à praia/diário.txt")
        assertEquals(listOf("diário.txt", "nota (2).txt"), board.list("/Viagem à praia").map { it.name })
        val back = Memory()
        board.download("/Viagem à praia/diário.txt", back)
        assertContentEquals(text, back.out.toByteArray())
        board.delete("/Viagem à praia")
        assertFalse(File(sim.card, "Viagem à praia").exists())
        assertEquals(BoardError.NOT_FOUND, assertFailsWith<BoardException> { board.list("/nada") }.error)
        assertTrue(board.space().total > 0)
        val many = File(sim.card, "muitos").apply { mkdir() }
        repeat(300) { File(many, "arquivo com nome comprido número $it.txt").writeText("x") }
        assertEquals(300, board.list("/muitos").size)
    }

    @Test
    fun `controla enquanto um arquivo anda`() = run(bytesPerSecond = 60_000) { sim, board ->
        val data = Random(1).nextBytes(300_000)
        File(sim.card, "grande.bin").writeBytes(data)
        val target = Memory()
        val job = launch { board.download("/grande.bin", target) }
        delay(500)
        var worst = 0L
        repeat(10) {
            val started = System.nanoTime()
            board.list("/")
            worst = maxOf(worst, (System.nanoTime() - started) / 1_000_000)
        }
        println("Resposta mais lenta com um arquivo a caminho: $worst ms")
        assertTrue(job.isActive, "ainda estava andando")
        assertTrue(worst < 1000, "$worst ms")
        job.cancel()
        job.join()
        // Cancelled for good: another one starts right away.
        val again = Memory()
        File(sim.card, "pequeno.bin").writeBytes(data.copyOf(5000))
        board.download("/pequeno.bin", again)
        assertContentEquals(data.copyOf(5000), again.out.toByteArray())
    }

    @Test
    fun `usa o Wi-Fi e volta ao Bluetooth`() = run { sim, board ->
        val boards = MutableStateFlow<BoardClient?>(board)
        withTimeout(5000) { board.status.first { it?.wifi == true } }
        var reachable = true
        var asked = 0
        val transfers = Transfers(this, boards, "Teste") { offer ->
            ++asked
            if (reachable) lan(offer) else null
        }
        val data = Random(2).nextBytes(6_000_000)
        val started = System.nanoTime()
        transfers.upload(Bytes(data), PutMode.NEW, "/foto.bin")
        var fast = false
        withTimeout(40_000) { transfers.items.first { all -> all.forEach { fast = fast || it.fast }; all.all { it.finished } } }
        println("6 MB pelo Wi-Fi cifrado em ${(System.nanoTime() - started) / 1_000_000} ms")
        assertEquals(Transfer.State.DONE, transfers.items.value.single().state, transfers.items.value.single().error)
        assertTrue(fast)
        assertContentEquals(data, File(sim.card, "foto.bin").readBytes())
        transfers.clearFinished()

        reachable = false
        asked = 0
        val back = Memory()
        transfers.download("/foto.bin", data.size.toLong(), back)
        transfers.download("/foto.bin", data.size.toLong(), Memory())
        withTimeout(40_000) { transfers.items.first { all -> all.all { it.finished } } }
        assertTrue(transfers.items.value.all { it.state == Transfer.State.DONE && !it.fast })
        assertEquals(1, asked, "não insiste em uma rede que não deixa")
        assertTrue(back.finished)
        assertContentEquals(data, back.out.toByteArray())
    }

    @Test
    fun `continua depois de cair`(): Unit = Simulator(bytesPerSecond = 400_000).use { sim ->
        runBlocking(Dispatchers.Default) {
            withTimeout(60_000) {
                val boards = MutableStateFlow<BoardClient?>(null)
                val drops = AtomicInteger()
                val keeper = launch {
                    while (true) {
                        val client = BoardClient.connect(PlainLink(sim.socket()), "Teste")
                        boards.value = client
                        client.closed.await()
                        boards.value = null
                        drops.incrementAndGet()
                        delay(100)
                    }
                }
                val transfers = Transfers(this, boards, "Teste") { null }
                val data = Random(3).nextBytes(900_000)
                suspend fun dropAt(done: Long) {
                    val client = boards.first { it?.alive == true }!!
                    transfers.items.first { it.single().done > done }
                    client.close()
                }
                transfers.upload(Slow(data), PutMode.NEW, "/subiu.bin")
                dropAt(200_000)
                boards.first { it == null }
                dropAt(500_000)
                transfers.items.first { it.single().finished }
                assertEquals(null, transfers.items.value.single().error)
                assertContentEquals(data, File(sim.card, "subiu.bin").readBytes())
                transfers.clearFinished()

                val back = Memory()
                transfers.download("/subiu.bin", data.size.toLong(), back)
                dropAt(300_000)
                transfers.items.first { it.single().finished }
                assertContentEquals(data, back.out.toByteArray())
                assertEquals(3, drops.get())

                val given = Memory()
                val id = transfers.download("/subiu.bin", data.size.toLong(), given)
                transfers.items.first { all -> all.last().done > 100_000 }
                transfers.cancel(id)
                transfers.items.first { all -> all.last().finished }
                assertEquals(Transfer.State.CANCELLED, transfers.items.value.last().state)
                assertTrue(given.discarded)
                keeper.cancel()
                boards.value?.close()
            }
        }
    }

    private fun savePpm(file: File, pixels: ShortArray) = file.outputStream().buffered().use { out ->
        out.write("P6 320 170 255\n".toByteArray())
        for (p in pixels) {
            val v = p.toInt()
            out.write((v shr 8) and 0xF8)
            out.write((v shr 3) and 0xFC)
            out.write((v shl 3) and 0xF8)
        }
    }
}
