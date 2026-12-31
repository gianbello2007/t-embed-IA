package io.github.gianbello2007.tembed

import android.content.Intent
import io.github.gianbello2007.tembed.protocol.Link
import io.github.gianbello2007.tembed.protocol.PlainLink
import java.net.InetSocketAddress
import java.net.Socket
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

/** The firmware on the simulator (docs/PHONE_APP.md): `--es sim 10.0.2.2:7777`. */
fun standFrom(intent: Intent): (suspend () -> Link)? {
    val (host, port) = intent.getStringExtra("sim")?.split(':') ?: return null
    return {
        withContext(Dispatchers.IO) {
            val socket = Socket()
            socket.connect(InetSocketAddress(host, port.toInt()), 5000)
            PlainLink(socket)
        }
    }
}
