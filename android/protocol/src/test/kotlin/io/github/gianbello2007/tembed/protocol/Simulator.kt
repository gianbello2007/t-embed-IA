package io.github.gianbello2007.tembed.protocol

import java.io.File
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import org.junit.jupiter.api.Assumptions.assumeTrue

/**
 * The firmware on the simulator, serving one phone over TCP in place of the
 * Bluetooth (tests/sim).  TEMBED_SIM is the program built by
 * `SIM_BUILD_ONLY=1 tests/sim/run.sh <folder>`.
 */
class Simulator(bytesPerSecond: Int = 0) : AutoCloseable {
    val card: File = kotlin.io.path.createTempDirectory("cartao").toFile()
    val port = ServerSocket(0).use { it.localPort }
    private val process: Process

    init {
        val program = System.getenv("TEMBED_SIM")
        assumeTrue(!program.isNullOrEmpty(), "TEMBED_SIM não definido")
        File(System.getenv("TEMBED_CARD")).copyRecursively(card, overwrite = true)
        val builder = ProcessBuilder(program, "--serve", "$port", card.path, "127.0.0.1").redirectErrorStream(true)
        if (bytesPerSecond > 0) builder.environment()["SIM_BLE_RATE"] = "$bytesPerSecond"
        process = builder.start()
        val output = process.inputStream.bufferedReader()
        while (true) {
            val line = output.readLine() ?: error("O simulador não abriu")
            if (line.startsWith("Servindo")) break
        }
        Thread { output.forEachLine { println("sim: $it") } }.apply { isDaemon = true }.start()
    }

    fun socket() = Socket(InetAddress.getLoopbackAddress(), port)

    override fun close() {
        process.destroyForcibly().waitFor()
        card.deleteRecursively()
    }
}
