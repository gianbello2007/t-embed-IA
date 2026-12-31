package io.github.gianbello2007.tembed

import android.app.Application
import android.net.Uri
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.ProcessLifecycleOwner
import io.github.gianbello2007.tembed.files.DownloadsTarget
import io.github.gianbello2007.tembed.files.PhoneFile
import io.github.gianbello2007.tembed.files.TransferService
import io.github.gianbello2007.tembed.link.Connection
import io.github.gianbello2007.tembed.link.openLan
import io.github.gianbello2007.tembed.protocol.Entry
import io.github.gianbello2007.tembed.protocol.PutMode
import io.github.gianbello2007.tembed.protocol.Transfers
import java.util.concurrent.ConcurrentHashMap
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch

/** What outlives the screens: the connection and the files on their way. */
class TEmbedApp : Application() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Default)
    lateinit var connection: Connection
        private set
    lateinit var transfers: Transfers
        private set

    /** Where the files received were saved, by transfer. */
    val saved = ConcurrentHashMap<Int, Uri>()

    private var leaving: Job? = null

    override fun onCreate() {
        super.onCreate()
        connection = Connection(this, scope)
        transfers = Transfers(scope, connection.board, connection.phoneName) { offer -> openLan(this, offer) }
        ProcessLifecycleOwner.get().lifecycle.addObserver(object : DefaultLifecycleObserver {
            override fun onStart(owner: LifecycleOwner) {
                leaving?.cancel()
                connection.want(true)
            }

            // The board takes one phone at a time, and a connection costs
            // battery: it ends a while after the app leaves the screen.
            override fun onStop(owner: LifecycleOwner) {
                leaving = scope.launch {
                    delay(30.seconds)
                    transfers.items.first { items -> items.all { it.finished } }
                    connection.want(false)
                }
            }
        })
    }

    fun send(file: PhoneFile, folder: String, mode: PutMode) {
        transfers.upload(file.source, mode, join(folder, file.name))
        TransferService.start(this)
    }

    fun receive(folder: String, entry: Entry) {
        val target = DownloadsTarget(this, entry.name)
        saved[transfers.download(join(folder, entry.name), entry.size, target)] = target.uri
        TransferService.start(this)
    }
}

fun join(folder: String, name: String) = if (folder == "/") "/$name" else "$folder/$name"
