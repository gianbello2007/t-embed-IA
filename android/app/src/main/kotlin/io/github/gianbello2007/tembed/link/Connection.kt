package io.github.gianbello2007.tembed.link

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.os.Build
import android.os.ParcelUuid
import android.provider.Settings
import androidx.core.content.ContextCompat
import androidx.core.content.edit
import io.github.gianbello2007.tembed.protocol.BoardClient
import io.github.gianbello2007.tembed.protocol.Link
import io.github.gianbello2007.tembed.protocol.Protocol
import java.io.IOException
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.channels.awaitClose
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.callbackFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull

sealed interface LinkState {
    /** The app may not use the Bluetooth yet. */
    data object NoPermission : LinkState

    data object BluetoothOff : LinkState

    /** No board chosen. */
    data object NoBoard : LinkState

    data object Searching : LinkState

    data class Connecting(val pairing: Boolean = false) : LinkState

    /** Known, but out of reach or with its Bluetooth off; it keeps trying. */
    data object Away : LinkState

    /** The board forgot this phone. */
    data object PairAgain : LinkState

    data class Connected(val board: BoardClient) : LinkState
}

/**
 * Keeps the board connected while the app is in use: finds it, pairs once and
 * comes back by itself when the connection drops.
 */
@SuppressLint("MissingPermission")
class Connection(private val context: Context, private val scope: CoroutineScope) {
    private val adapter: BluetoothAdapter? = context.getSystemService(BluetoothManager::class.java)?.adapter
    private val prefs = context.getSharedPreferences("aparelho", Context.MODE_PRIVATE)

    private val _state = MutableStateFlow<LinkState>(LinkState.NoBoard)
    val state: StateFlow<LinkState> = _state

    /** The board connected now. */
    private val _board = MutableStateFlow<BoardClient?>(null)
    val board: StateFlow<BoardClient?> = _board

    /** What went wrong in the last thing the person asked for. */
    private val _problem = MutableStateFlow<String?>(null)
    val problem: StateFlow<String?> = _problem

    private var job: Job? = null
    private var wanted = false

    /** Only in test builds: something in the place of the Bluetooth. */
    private var stand: (suspend () -> Link)? = null

    val phoneName: String =
        Settings.Global.getString(context.contentResolver, Settings.Global.DEVICE_NAME)?.takeIf { it.isNotBlank() } ?: Build.MODEL

    val known: Boolean get() = prefs.getString(ADDRESS, null) != null

    init {
        ContextCompat.registerReceiver(
            context,
            object : BroadcastReceiver() {
                override fun onReceive(context: Context, intent: Intent) {
                    when (intent.getIntExtra(BluetoothAdapter.EXTRA_STATE, 0)) {
                        BluetoothAdapter.STATE_ON, BluetoothAdapter.STATE_OFF -> refresh()
                    }
                }
            },
            IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED),
            ContextCompat.RECEIVER_EXPORTED,
        )
    }

    fun permitted() = PERMISSIONS.all { ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED }

    /** The app came to the screen or left it. */
    @Synchronized
    fun want(on: Boolean) {
        wanted = on
        if (on) {
            if (job?.isActive != true) start()
        } else {
            stop()
            if (_state.value !is LinkState.PairAgain) settle()
        }
    }

    /** The permission or the Bluetooth of the phone changed. */
    @Synchronized
    fun refresh() {
        if (!wanted) return settle()
        stop()
        start()
    }

    /** Looks for a board and pairs with it. */
    @Synchronized
    fun search() {
        _problem.value = null
        stop()
        if (!ready()) return
        job = scope.launch {
            _state.value = LinkState.Searching
            val device = try {
                withTimeoutOrNull(20.seconds) { nearest() }
            } catch (e: IOException) {
                _problem.value = e.message
                _state.value = LinkState.NoBoard
                return@launch
            }
            if (device == null) {
                _problem.value = "Nenhum T-Embed por perto. Abra o app Celular nele e ligue o Bluetooth."
                _state.value = LinkState.NoBoard
                return@launch
            }
            stay(device, first = true)
        }
    }

    /** Leaves the board, on the phone's side. */
    @Synchronized
    fun forget() {
        stop()
        val address = prefs.getString(ADDRESS, null)
        prefs.edit { remove(ADDRESS) }
        if (address != null && ready()) unpair(address)
        settle()
    }

    /** After the board forgot this phone: from the beginning. */
    fun pairAgain() {
        forget()
        search()
    }

    fun clearProblem() {
        _problem.value = null
    }

    @Synchronized
    fun use(stand: suspend () -> Link) {
        this.stand = stand
        wanted = true
        stop()
        start()
    }

    private fun stop() {
        job?.cancel()
        job = null
        _board.value?.close()
        _board.value = null
    }

    private fun ready(): Boolean {
        val missing = when {
            !permitted() -> LinkState.NoPermission
            adapter?.isEnabled != true -> LinkState.BluetoothOff
            else -> return true
        }
        _state.value = missing
        return false
    }

    /** The state with nothing going on. */
    private fun settle() {
        if (!ready()) return
        _state.value = if (known) LinkState.Away else LinkState.NoBoard
    }

    private fun start() {
        val stand = stand
        if (stand != null) {
            job = scope.launch {
                while (true) {
                    _state.value = LinkState.Connecting()
                    try {
                        serve(stand())
                    } catch (_: IOException) {
                        delay(500.milliseconds)
                    }
                }
            }
            return
        }
        if (!ready()) return
        val address = prefs.getString(ADDRESS, null)
        if (address == null) {
            _state.value = LinkState.NoBoard
            return
        }
        job = scope.launch { stay(adapter!!.getRemoteDevice(address), first = false) }
    }

    /** Connected, or trying to be, until told otherwise. */
    private suspend fun stay(device: BluetoothDevice, first: Boolean) {
        var pairing = first
        var refused = 0
        var tries = 0
        _state.value = LinkState.Connecting()
        while (true) {
            try {
                val link = BleLink.connect(context, device) { _state.value = LinkState.Connecting(pairing = true) }
                prefs.edit { putString(ADDRESS, device.address) }
                pairing = false
                tries = 0
                refused = 0
                serve(link)
                _state.value = LinkState.Connecting()
                continue
            } catch (_: BondLostException) {
                // Once may be bad luck of the radio.
                if (++refused >= 2) {
                    _state.value = LinkState.PairAgain
                    return
                }
            } catch (e: PairingException) {
                _problem.value = e.message
                if (first || !known) {
                    _state.value = if (known) LinkState.Away else LinkState.NoBoard
                    return
                }
                _state.value = LinkState.PairAgain
                return
            } catch (e: IOException) {
                if (pairing && ++tries >= 3) {
                    _problem.value = e.message
                    _state.value = LinkState.NoBoard
                    return
                }
                if (!pairing) _state.value = LinkState.Away
            }
            // Android needs a moment between one connection and the next.
            delay(400.milliseconds)
        }
    }

    private suspend fun serve(link: Link) {
        val client = try {
            BoardClient.connect(link, phoneName)
        } catch (e: Throwable) {
            link.close()
            throw e
        }
        try {
            _board.value = client
            _state.value = LinkState.Connected(client)
            _problem.value = null
            client.setClock(System.currentTimeMillis() / 1000)
            client.closed.await()
        } finally {
            _board.value = null
            client.close()
        }
    }

    /** The closest board announcing itself. */
    private suspend fun nearest(): BluetoothDevice {
        val found = HashMap<String, ScanResult>()
        val results = callbackFlow {
            val scanner = adapter?.bluetoothLeScanner ?: throw IOException("Ligue o Bluetooth do celular.")
            val callback = object : ScanCallback() {
                override fun onScanResult(callbackType: Int, result: ScanResult) {
                    trySend(result)
                }

                override fun onScanFailed(errorCode: Int) {
                    close(IOException("O Android não deixou procurar agora. Tente de novo em meio minuto."))
                }
            }
            scanner.startScan(
                listOf(ScanFilter.Builder().setServiceUuid(ParcelUuid.fromString(Protocol.SERVICE)).build()),
                ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(),
                callback,
            )
            awaitClose { runCatching { scanner.stopScan(callback) } }
        }
        val first = results.first()
        found[first.device.address] = first
        withTimeoutOrNull(700.milliseconds) { results.collect { found[it.device.address] = it } }
        return found.values.maxBy { it.rssi }.device
    }

    /** Android has no public way to undo a pairing; when this one is refused, its settings do it. */
    private fun unpair(address: String) {
        val device = adapter?.getRemoteDevice(address) ?: return
        if (device.bondState == BluetoothDevice.BOND_NONE) return
        runCatching { device.javaClass.getMethod("removeBond").invoke(device) }
    }

    companion object {
        private const val ADDRESS = "endereco"

        val PERMISSIONS: Array<String> = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
        } else {
            arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)
        }
    }
}
