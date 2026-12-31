package io.github.gianbello2007.tembed.protocol

import kotlin.test.Test
import kotlin.test.assertContentEquals
import kotlin.test.assertEquals
import kotlin.test.assertFailsWith
import kotlin.test.assertNotNull
import kotlin.test.assertNull

class PiecesTest {
    @Test
    fun `quadros cortados em qualquer lugar voltam inteiros`() {
        val payload = ByteArray(1000) { it.toByte() }
        val stream = encodeFrame(Protocol.PING, 3, payload) + encodeFrame(Protocol.STATUS, 4, ByteArray(0))
        for (size in intArrayOf(1, 3, 7, 495, 5000)) {
            val got = ArrayList<Frame>()
            val parser = FrameParser(got::add)
            for (at in stream.indices step size) parser.feed(stream, at, minOf(at + size, stream.size))
            assertEquals(listOf(3, 4), got.map { it.id })
            assertContentEquals(payload, got[0].payload)
        }
        assertFailsWith<LinkClosedException> { FrameParser {}.feed(byteArrayOf(1, 1, -1, -1)) }
    }

    @Test
    fun `um pacote perdido aparece`() {
        val writer = PacketWriter()
        val packets = (0 until 300).flatMap { writer.cut(ByteArray(500) { i -> i.toByte() }, 495) }
        assertEquals(600, packets.size)
        val reader = PacketReader()
        for (p in packets) assertNotNull(reader.open(p))
        val other = PacketReader()
        assertNotNull(other.open(packets[0]))
        assertNull(other.open(packets[2]))
    }

    @Test
    fun `texto cortado sem partir um caractere`() {
        val text = "ação 😀".repeat(3)
        var rest = text
        val pieces = ArrayList<String>()
        while (rest.isNotEmpty()) {
            val piece = rest.takeBytes(10)
            pieces += piece
            rest = rest.substring(piece.length)
        }
        assertEquals(text, pieces.joinToString(""))
        for (p in pieces) assert(p.toByteArray().size <= 10)
        assertEquals("aç", PayloadReader(Payload().str8("ação", 4).build()).str8())
    }

    @Test
    fun `imagem estragada nao passa`() {
        val codec = ScreenCodec(320, 170)
        assertEquals(false, codec.decode(byteArrayOf(0xF0.toByte()), 1, true))
        assertEquals(false, codec.decode(byteArrayOf(0xE3.toByte(), 1), 2, true))
        assertEquals(false, codec.decode(byteArrayOf(0xC0.toByte()), 1, true))
        assertEquals(true, codec.decode(byteArrayOf(0xE3.toByte(), 0xF8.toByte(), 0, 0x7F), 4, true))
        assertEquals(0xF800.toShort(), codec.pixels[64])
        assertEquals(0, codec.pixels[65])
    }
}
