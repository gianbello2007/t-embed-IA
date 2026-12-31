package io.github.gianbello2007.tembed

import android.Manifest
import android.app.Activity
import android.bluetooth.BluetoothAdapter
import android.content.Intent
import android.net.Uri
import android.os.Build
import android.os.Bundle
import android.provider.Settings
import androidx.activity.ComponentActivity
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.consumeWindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.core.content.IntentCompat
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.gianbello2007.tembed.link.Connection
import io.github.gianbello2007.tembed.link.LinkState
import io.github.gianbello2007.tembed.ui.BoardScreen
import io.github.gianbello2007.tembed.ui.ControlScreen
import io.github.gianbello2007.tembed.ui.DeviceScreen
import io.github.gianbello2007.tembed.ui.FilesScreen
import io.github.gianbello2007.tembed.ui.Icons
import io.github.gianbello2007.tembed.ui.TEmbedTheme
import io.github.gianbello2007.tembed.ui.TransfersBar
import io.github.gianbello2007.tembed.ui.Watching
import io.github.gianbello2007.tembed.ui.rememberBoardScreen
import kotlinx.coroutines.flow.MutableStateFlow

class MainActivity : ComponentActivity() {
    private val app get() = application as TEmbedApp

    /** Files other apps shared, waiting for a folder on the card. */
    private val shared = MutableStateFlow<List<Uri>>(emptyList())

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        if (savedInstanceState == null) take(intent)
        setContent {
            TEmbedTheme {
                val files by shared.collectAsStateWithLifecycle()
                Root(app, files) { shared.value = emptyList() }
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        take(intent)
    }

    private fun take(intent: Intent) {
        standFrom(intent)?.let(app.connection::use)
        when (intent.action) {
            Intent.ACTION_SEND -> IntentCompat.getParcelableExtra(intent, Intent.EXTRA_STREAM, Uri::class.java)?.let { shared.value = listOf(it) }
            Intent.ACTION_SEND_MULTIPLE ->
                IntentCompat.getParcelableArrayListExtra(intent, Intent.EXTRA_STREAM, Uri::class.java)?.let { shared.value = it }
        }
    }
}

private enum class Tab { DEVICE, FILES }

@Composable
private fun Root(app: TEmbedApp, shared: List<Uri>, onSharedDone: () -> Unit) {
    val state by app.connection.state.collectAsStateWithLifecycle()
    val board = (state as? LinkState.Connected)?.board
    var tab by rememberSaveable { mutableStateOf(Tab.DEVICE) }
    var controlling by rememberSaveable { mutableStateOf(false) }
    val snackbar = remember { SnackbarHostState() }
    val permission = rememberPermission(app.connection)
    val bluetooth = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) {
        if (it.resultCode == Activity.RESULT_OK) app.connection.refresh()
    }
    val picture: BoardScreen = rememberBoardScreen(
        board,
        when {
            controlling -> Watching.LIVE
            tab == Tab.DEVICE -> Watching.GLANCE
            else -> Watching.OFF
        },
    )

    LaunchedEffect(shared) {
        if (shared.isNotEmpty()) {
            controlling = false
            tab = Tab.FILES
        }
    }
    AskForNotifications(app)
    BackHandler(controlling) { controlling = false }
    BackHandler(!controlling && tab != Tab.DEVICE) { tab = Tab.DEVICE }

    Scaffold(
        snackbarHost = { SnackbarHost(snackbar) },
        containerColor = MaterialTheme.colorScheme.background,
        contentWindowInsets = WindowInsets(0, 0, 0, 0),
        bottomBar = {
            Column {
                TransfersBar(app, controlling)
                AnimatedVisibility(!controlling) {
                    NavigationBar(containerColor = MaterialTheme.colorScheme.surfaceContainer) {
                        for ((which, icon, label) in listOf(
                            Triple(Tab.DEVICE, Icons.Device, "Aparelho"),
                            Triple(Tab.FILES, Icons.Folder, "Arquivos"),
                        )) {
                            NavigationBarItem(
                                selected = tab == which,
                                onClick = { tab = which },
                                icon = { Icon(icon, null) },
                                label = { Text(label) },
                                colors = NavigationBarItemDefaults.colors(
                                    indicatorColor = MaterialTheme.colorScheme.primaryContainer,
                                    selectedIconColor = MaterialTheme.colorScheme.onPrimaryContainer,
                                ),
                            )
                        }
                    }
                }
            }
        },
    ) { inside ->
        Box(Modifier.fillMaxSize().padding(inside).consumeWindowInsets(inside)) {
            when {
                controlling -> ControlScreen(board, picture, snackbar) { controlling = false }
                tab == Tab.DEVICE -> DeviceScreen(
                    connection = app.connection,
                    state = state,
                    picture = picture,
                    onPermission = permission,
                    onBluetooth = { bluetooth.launch(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE)) },
                    onControl = { controlling = true },
                    onFiles = { tab = Tab.FILES },
                )
                else -> FilesScreen(app, board, shared, onSharedDone, snackbar)
            }
        }
    }
}

/** Asks for the Bluetooth; refused twice, Android only gives it in the settings. */
@Composable
private fun rememberPermission(connection: Connection): () -> Unit {
    val context = LocalContext.current
    var asked by rememberSaveable { mutableStateOf(0) }
    val launcher = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { given ->
        if (given.isNotEmpty() && given.values.all { it }) connection.refresh() else ++asked
    }
    return {
        if (asked < 2) {
            launcher.launch(Connection.PERMISSIONS)
        } else {
            context.startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", context.packageName, null)))
        }
    }
}

/** With the first file, so its progress can show with the app closed. */
@Composable
private fun AskForNotifications(app: TEmbedApp) {
    if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) return
    val items by app.transfers.items.collectAsStateWithLifecycle()
    val launcher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) {}
    val any = items.isNotEmpty()
    LaunchedEffect(any) { if (any) launcher.launch(Manifest.permission.POST_NOTIFICATIONS) }
}
