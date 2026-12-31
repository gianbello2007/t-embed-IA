package io.github.gianbello2007.tembed.link

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import androidx.core.content.ContextCompat
import io.github.gianbello2007.tembed.protocol.Link
import io.github.gianbello2007.tembed.protocol.LinkClosedException
import io.github.gianbello2007.tembed.protocol.PacketReader
import io.github.gianbello2007.tembed.protocol.PacketWriter
import io.github.gianbello2007.tembed.protocol.Protocol
import io.github.gianbello2007.tembed.protocol.bluetoothChunk
import java.io.IOException
import java.util.UUID
import kotlin.time.Duration
import kotlin.time.Duration.Companion.milliseconds
import kotlin.time.Duration.Companion.seconds
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.channels.ReceiveChannel
import kotlinx.coroutines.delay
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull

/** The person did not confirm the code, or it was wrong. */
class PairingException(message: String) : IOException(message)

/** The board forgot this phone, but Android still remembers the board. */
class BondLostException : IOException("O T-Embed não reconhece mais este celular.")

/** A Bluetooth connection with the board, paired and ready. */
@SuppressLint("MissingPermission")
class BleLink private constructor(private val context: Context, private val device: BluetoothDevice) : BluetoothGattCallback(), Link {
    private val arrived = Channel<ByteArray>(Channel.UNLIMITED)
    override val incoming: ReceiveChannel<ByteArray> get() = arrived
    private val writer = PacketWriter()
    private val reader = PacketReader()
    private val sending = Mutex()
    private val written = Channel<Int>(Channel.CONFLATED)

    @Volatile private var gatt: BluetoothGatt? = null
    @Volatile private var ended = false
    @Volatile private var endStatus = 0
    private var packet = 20
    private lateinit var toBoard: BluetoothGattCharacteristic

    private val connected = CompletableDeferred<Boolean>()
    private val mtu = CompletableDeferred<Int>()
    private val services = CompletableDeferred<Int>()
    private val subscribed = Channel<Int>(Channel.CONFLATED)

    override val chunk: Int get() = bluetoothChunk(packet)

    // ------------------------------------------------------------- callbacks

    override fun onConnectionStateChange(gatt: BluetoothGatt, status: Int, newState: Int) {
        if (newState == BluetoothProfile.STATE_CONNECTED && status == BluetoothGatt.GATT_SUCCESS) {
            connected.complete(true)
        } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
            endStatus = status
            connected.complete(false)
            close()
        }
    }

    override fun onMtuChanged(gatt: BluetoothGatt, value: Int, status: Int) {
        mtu.complete(if (status == BluetoothGatt.GATT_SUCCESS) value else 23)
    }

    override fun onServicesDiscovered(gatt: BluetoothGatt, status: Int) {
        services.complete(status)
    }

    override fun onDescriptorWrite(gatt: BluetoothGatt, descriptor: BluetoothGattDescriptor, status: Int) {
        subscribed.trySend(status)
    }

    override fun onCharacteristicWrite(gatt: BluetoothGatt, characteristic: BluetoothGattCharacteristic, status: Int) {
        written.trySend(status)
    }

    override fun onCharacteristicChanged(gatt: BluetoothGatt, characteristic: BluetoothGattCharacteristic, value: ByteArray) = received(value)

    @Deprecated("Android 12 and older")
    @Suppress("DEPRECATION")
    override fun onCharacteristicChanged(gatt: BluetoothGatt, characteristic: BluetoothGattCharacteristic) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) characteristic.value?.let { received(it.copyOf()) }
    }

    private fun received(value: ByteArray) {
        val bytes = reader.open(value)
        // Something was lost: better to connect again than to go on wrong.
        if (bytes == null) close() else arrived.trySend(bytes)
    }

    // ------------------------------------------------------------ connection

    private suspend fun open(onPairing: () -> Unit) {
        val gatt = device.connectGatt(context, false, this, BluetoothDevice.TRANSPORT_LE)
            ?: throw IOException("O Bluetooth do celular não respondeu.")
        this.gatt = gatt
        if (ended) throw LinkClosedException()
        if (connected.within(12.seconds) != true) throw LinkClosedException("O T-Embed não respondeu.")
        gatt.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH)

        val known = device.bondState == BluetoothDevice.BOND_BONDED
        if (!known) pair(onPairing)
        try {
            if (!gatt.requestMtu(517)) throw LinkClosedException()
            packet = minOf((mtu.within(8.seconds) ?: throw LinkClosedException()) - 3, PACKET)
            gatt.setPreferredPhy(BluetoothDevice.PHY_LE_2M_MASK, BluetoothDevice.PHY_LE_2M_MASK, BluetoothDevice.PHY_OPTION_NO_PREFERRED)
            if (!gatt.discoverServices() || services.within(12.seconds) != BluetoothGatt.GATT_SUCCESS) throw LinkClosedException()
            val service = gatt.getService(UUID.fromString(Protocol.SERVICE)) ?: throw IOException("Este aparelho não tem o firmware T-Embed AI.")
            toBoard = service.getCharacteristic(UUID.fromString(Protocol.TO_BOARD))
            subscribe(gatt, service.getCharacteristic(UUID.fromString(Protocol.TO_PHONE)))
        } catch (e: LinkClosedException) {
            if (known && (endStatus in KEY_MISSING || device.bondState != BluetoothDevice.BOND_BONDED)) throw BondLostException()
            throw e
        }
    }

    private suspend fun pair(onPairing: () -> Unit) {
        onPairing()
        val done = CompletableDeferred<Boolean>()
        val receiver = object : BroadcastReceiver() {
            override fun onReceive(context: Context, intent: Intent) {
                @Suppress("DEPRECATION")
                val about = intent.getParcelableExtra<BluetoothDevice>(BluetoothDevice.EXTRA_DEVICE)
                if (about?.address != device.address) return
                when (intent.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE, BluetoothDevice.ERROR)) {
                    BluetoothDevice.BOND_BONDED -> done.complete(true)
                    BluetoothDevice.BOND_NONE -> done.complete(false)
                }
            }
        }
        // The broadcast comes from the Bluetooth app, which is not the system user.
        ContextCompat.registerReceiver(
            context,
            receiver,
            IntentFilter(BluetoothDevice.ACTION_BOND_STATE_CHANGED),
            ContextCompat.RECEIVER_EXPORTED,
        )
        try {
            if (device.bondState == BluetoothDevice.BOND_NONE && !device.createBond()) {
                throw PairingException("O Android não deixou parear. Desligue e ligue o Bluetooth.")
            }
            if (device.bondState != BluetoothDevice.BOND_BONDED && done.within(60.seconds) != true) {
                throw PairingException("Não pareou. Abra o app Celular no T-Embed e confira o código.")
            }
        } finally {
            context.unregisterReceiver(receiver)
        }
    }

    /** Asks for the notifications; the board only accepts on the encrypted link. */
    private suspend fun subscribe(gatt: BluetoothGatt, toPhone: BluetoothGattCharacteristic) {
        if (!gatt.setCharacteristicNotification(toPhone, true)) throw LinkClosedException()
        val descriptor = toPhone.getDescriptor(CLIENT_CONFIGURATION) ?: throw LinkClosedException()
        repeat(4) { attempt ->
            val asked = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                gatt.writeDescriptor(descriptor, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE) == BluetoothStatusCodes.SUCCESS
            } else {
                @Suppress("DEPRECATION")
                descriptor.value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
                @Suppress("DEPRECATION")
                gatt.writeDescriptor(descriptor)
            }
            // With the encryption still being set up, Android answers with an error first.
            if (asked && withTimeoutOrNull(8.seconds) { subscribed.receive() } == BluetoothGatt.GATT_SUCCESS) return
            if (ended) throw LinkClosedException()
            delay((250 * (attempt + 1)).milliseconds)
        }
        throw LinkClosedException("O T-Embed não aceitou a conexão.")
    }

    private suspend fun <T> CompletableDeferred<T>.within(time: Duration): T? = withTimeoutOrNull(time) {
        while (!isCompleted) {
            // The end of the connection comes in another callback.
            if (ended && this@within !== connected) return@withTimeoutOrNull null
            delay(20.milliseconds)
        }
        await()
    }

    override suspend fun send(bytes: ByteArray) = sending.withLock {
        for (part in writer.cut(bytes, packet)) {
            var busy = 0
            while (true) {
                val gatt = gatt
                if (ended || gatt == null) throw LinkClosedException()
                written.tryReceive()
                if (write(gatt, part)) break
                // Another operation of the system is on the way.
                if (++busy > 600) {
                    close()
                    throw LinkClosedException()
                }
                delay(5.milliseconds)
            }
            // Android says when there is room for the next one.
            val status = withTimeoutOrNull(10.seconds) { written.receiveCatching().getOrNull() }
            if (status != BluetoothGatt.GATT_SUCCESS) {
                close()
                throw LinkClosedException()
            }
        }
    }

    private fun write(gatt: BluetoothGatt, part: ByteArray): Boolean =
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            gatt.writeCharacteristic(toBoard, part, BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE) == BluetoothStatusCodes.SUCCESS
        } else {
            @Suppress("DEPRECATION")
            toBoard.apply {
                writeType = BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
                value = part
            }
            @Suppress("DEPRECATION")
            gatt.writeCharacteristic(toBoard)
        }

    @Synchronized
    override fun close() {
        ended = true
        arrived.close()
        written.close()
        gatt?.run {
            disconnect()
            close()
        }
        gatt = null
    }

    companion object {
        /** Two whole radio packets, as on the board (BleLink.cpp). */
        private const val PACKET = 495
        private val CLIENT_CONFIGURATION: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")

        // GATT_INSUFFICIENT_AUTHENTICATION, "PIN or key missing" and a failed
        // encryption check (MIC).
        private val KEY_MISSING = setOf(5, 6, 0x3D)

        suspend fun connect(context: Context, device: BluetoothDevice, onPairing: () -> Unit): BleLink {
            val link = BleLink(context, device)
            try {
                link.open(onPairing)
                return link
            } catch (e: Throwable) {
                link.close()
                throw e
            }
        }
    }
}
