package io.github.gianbello2007.tembed.link

import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import io.github.gianbello2007.tembed.protocol.FastLink
import io.github.gianbello2007.tembed.protocol.Link
import io.github.gianbello2007.tembed.protocol.WifiOffer
import java.io.IOException
import java.net.InetAddress
import java.net.InetSocketAddress
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

/** Reaches the board through the Wi-Fi of the phone, if they share a network. */
suspend fun openLan(context: Context, offer: WifiOffer): Link? = withContext(Dispatchers.IO) {
    val manager = context.getSystemService(ConnectivityManager::class.java)
    // The Wi-Fi may not be the way to the internet (no signal there, or a
    // VPN), but it is the way to the board.
    @Suppress("DEPRECATION")
    val wifi = manager.allNetworks.firstOrNull {
        val can = manager.getNetworkCapabilities(it)
        can != null && can.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) && !can.hasTransport(NetworkCapabilities.TRANSPORT_VPN)
    } ?: return@withContext null
    val socket = wifi.socketFactory.createSocket()
    try {
        socket.connect(InetSocketAddress(InetAddress.getByAddress(offer.ip), offer.port), 2500)
        FastLink(socket, offer.key)
    } catch (_: IOException) {
        runCatching { socket.close() }
        null
    }
}
