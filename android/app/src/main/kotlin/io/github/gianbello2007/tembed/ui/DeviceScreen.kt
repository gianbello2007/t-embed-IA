package io.github.gianbello2007.tembed.ui

import android.content.Intent
import android.provider.Settings
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.gianbello2007.tembed.link.Connection
import io.github.gianbello2007.tembed.link.LinkState
import io.github.gianbello2007.tembed.protocol.BoardClient
import io.github.gianbello2007.tembed.protocol.BoardStatus
import io.github.gianbello2007.tembed.protocol.Space
import java.io.IOException

@Composable
fun DeviceScreen(
    connection: Connection,
    state: LinkState,
    picture: BoardScreen,
    onPermission: () -> Unit,
    onBluetooth: () -> Unit,
    onControl: () -> Unit,
    onFiles: () -> Unit,
) {
    var menu by remember { mutableStateOf(false) }
    var forgetting by remember { mutableStateOf(false) }
    Column(Modifier.fillMaxSize()) {
        TopBar("T-Embed") {
            if (connection.known) {
                Box {
                    IconButton({ menu = true }) { Icon(Icons.More, "Mais opções") }
                    DropdownMenu(menu, { menu = false }) {
                        DropdownMenuItem(
                            text = { Text("Esquecer este T-Embed") },
                            leadingIcon = { Icon(Icons.Trash, null) },
                            onClick = {
                                menu = false
                                forgetting = true
                            },
                        )
                    }
                }
            }
        }
        if (state is LinkState.Connected) {
            Connected(state.board, picture, onControl, onFiles)
        } else {
            Column(
                Modifier.fillMaxSize().verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.Center,
            ) { NotConnected(connection, state, onPermission, onBluetooth) }
        }
    }
    if (forgetting) {
        AlertDialog(
            onDismissRequest = { forgetting = false },
            title = { Text("Esquecer este T-Embed?") },
            text = { Text("Para usar de novo, será preciso parear com o código outra vez. Nada é apagado no aparelho.") },
            confirmButton = {
                TextButton({
                    forgetting = false
                    connection.forget()
                }) { Text("Esquecer") }
            },
            dismissButton = { TextButton({ forgetting = false }) { Text("Cancelar") } },
        )
    }
}

@Composable
private fun NotConnected(connection: Connection, state: LinkState, onPermission: () -> Unit, onBluetooth: () -> Unit) {
    val context = LocalContext.current
    val problem by connection.problem.collectAsStateWithLifecycle()
    when (state) {
        LinkState.NoPermission -> Message(
            "Vamos conectar",
            "O aplicativo fala com o T-Embed por Bluetooth. O Android pede a sua permissão para isso.",
            Mood.AWAKE,
        ) { Button(onPermission) { Text("Permitir") } }

        LinkState.BluetoothOff -> Message(
            "Bluetooth desligado",
            "Ligue o Bluetooth do celular para falar com o T-Embed.",
            Mood.SLEEPING,
        ) { Button(onBluetooth) { Text("Ligar o Bluetooth") } }

        LinkState.NoBoard -> Message(
            "Conectar um T-Embed",
            problem ?: "No aparelho, abra o app Celular e ligue o Bluetooth. Depois toque aqui.",
            if (problem == null) Mood.AWAKE else Mood.SAD,
        ) { Button(connection::search) { Text(if (problem == null) "Conectar" else "Tentar de novo") } }

        LinkState.Searching -> Message("Procurando…", "Deixe o T-Embed por perto, com o app Celular aberto.", Mood.WALKING)

        is LinkState.Connecting -> if (state.pairing) {
            Message(
                "Digite o código",
                "O Android vai pedir um código de 6 números: é o que está na tela do T-Embed. Se o pedido não abrir, ele está nas notificações.",
                Mood.AWAKE,
            )
        } else {
            Message("Conectando…", "Só um instante.", Mood.WALKING)
        }

        LinkState.Away -> Message(
            "Esperando o T-Embed",
            "Ele conecta sozinho quando estiver ligado e por perto, com o Bluetooth ligado no app Celular.",
            Mood.SLEEPING,
        )

        LinkState.PairAgain -> Message(
            "Pareie de novo",
            "O T-Embed não reconhece mais este celular. Abra o app Celular nele e pareie outra vez. " +
                "Se não der, esqueça o T-Embed nas configurações de Bluetooth do Android antes.",
            Mood.SAD,
        ) {
            Button(connection::pairAgain) { Text("Parear") }
            TextButton({ context.startActivity(Intent(Settings.ACTION_BLUETOOTH_SETTINGS)) }) { Text("Configurações de Bluetooth") }
        }

        is LinkState.Connected -> Unit
    }
}

@Composable
private fun Connected(board: BoardClient, picture: BoardScreen, onControl: () -> Unit, onFiles: () -> Unit) {
    val status by board.status.collectAsStateWithLifecycle()
    val latency by board.latency.collectAsStateWithLifecycle()
    var space by remember(board) { mutableStateOf<Space?>(null) }
    val card = status?.card == true
    LaunchedEffect(board, card) {
        space = if (!card) null else try {
            board.space()
        } catch (_: IOException) {
            null
        }
    }
    Column(
        Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(horizontal = 16.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Column(Modifier.widthIn(max = 560.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
            Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) {
                Drawing(picture, Modifier.clip(RoundedCornerShape(24.dp)).clickable(onClickLabel = "Abrir o controle remoto", onClick = onControl))
            }
            Row(horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                Action(Icons.Remote, "Controle remoto", Modifier.weight(1f), onControl)
                Action(Icons.Folder, "Arquivos", Modifier.weight(1f), onFiles)
            }
            Card(colors = CardDefaults.cardColors(MaterialTheme.colorScheme.surfaceContainerLow), shape = RoundedCornerShape(20.dp)) {
                val s = status
                Spacer(Modifier.height(5.dp))
                InfoRow(Icons.Bluetooth, "Conexão", if (latency == null) "Bluetooth" else "Bluetooth · resposta em $latency ms")
                Line()
                InfoRow(if (s?.charging == true) Icons.Charging else Icons.Battery, "Bateria", s?.let(::batteryText) ?: "…")
                Line()
                InfoRow(if (s?.wifi == false) Icons.WifiOff else Icons.Wifi, "Wi-Fi", s?.let(::wifiText) ?: "…")
                Line()
                InfoRow(
                    Icons.Card,
                    "MicroSD",
                    space?.let { "${sizeText(it.free)} livres de ${sizeText(it.total)}" } ?: if (s?.card == false) "Sem cartão" else "…",
                )
                Line()
                InfoRow(Icons.Clock, "Ligado há", s?.let { durationText(it.uptimeSeconds / 60) } ?: "…")
                Line()
                InfoRow(Icons.Cpu, "Firmware", board.info.firmware)
                Spacer(Modifier.height(5.dp))
            }
            Spacer(Modifier.height(8.dp))
        }
    }
}

@Composable
private fun Line() = HorizontalDivider(Modifier.padding(start = 50.dp), color = MaterialTheme.colorScheme.outlineVariant.copy(alpha = 0.6f))

@Composable
private fun Action(icon: ImageVector, label: String, modifier: Modifier, onClick: () -> Unit) {
    FilledTonalButton(onClick, modifier.height(52.dp), shape = RoundedCornerShape(16.dp)) {
        Icon(icon, null, Modifier.size(20.dp))
        Spacer(Modifier.width(10.dp))
        Text(label, maxLines = 1)
    }
}

private fun batteryText(s: BoardStatus): String = listOfNotNull(
    s.battery?.let { "$it%" } ?: "sem leitura",
    if (s.charging) "carregando" else null,
    s.minutesLeft?.let { if (s.charging) "cheia em ${durationText(it.toLong())}" else "dura mais ${durationText(it.toLong())}" },
).joinToString(" · ")

private fun wifiText(s: BoardStatus): String = if (!s.wifi) "Desconectado" else {
    val strength = when {
        s.rssi >= -60 -> "sinal forte"
        s.rssi >= -72 -> "sinal bom"
        else -> "sinal fraco"
    }
    "${s.network} · $strength"
}

/** The board as it is in the hand: the screen and the knob beside it. */
@Composable
private fun Drawing(picture: BoardScreen, modifier: Modifier) {
    Row(
        modifier
            .fillMaxWidth()
            .background(Color(0xFF14110E))
            .border(1.dp, MaterialTheme.colorScheme.outlineVariant, RoundedCornerShape(24.dp))
            .padding(14.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        BoardPicture(picture, Modifier.weight(1f).clip(RoundedCornerShape(8.dp)))
        Box(
            Modifier.size(56.dp).background(Color(0xFF2B2622), CircleShape).border(3.dp, Color(0xFF453E38), CircleShape),
            contentAlignment = Alignment.Center,
        ) { Box(Modifier.size(30.dp).background(Color(0xFF38322D), CircleShape)) }
    }
}
