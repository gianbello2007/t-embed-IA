package io.github.gianbello2007.tembed.ui

import android.content.ActivityNotFoundException
import android.content.Intent
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.gianbello2007.tembed.TEmbedApp
import io.github.gianbello2007.tembed.files.mimeOf
import io.github.gianbello2007.tembed.protocol.Transfer

/** The files on their way, above the tabs; a touch shows them all. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun TransfersBar(app: TEmbedApp, controlling: Boolean) {
    val items by app.transfers.items.collectAsStateWithLifecycle()
    if (items.isEmpty()) return
    var open by remember { mutableStateOf(false) }
    val now = items.firstOrNull { !it.finished && it.state != Transfer.State.WAITING } ?: items.firstOrNull { !it.finished }
    // The remote control only makes room for what is still moving.
    if (controlling && now == null) return
    Surface(
        onClick = { open = true },
        modifier = (if (controlling) Modifier.navigationBarsPadding() else Modifier).fillMaxWidth().padding(horizontal = 12.dp, vertical = 6.dp),
        shape = RoundedCornerShape(18.dp),
        color = MaterialTheme.colorScheme.surfaceContainerHighest,
    ) {
        if (now != null) {
            Item(now, more = items.count { !it.finished } - 1) {
                IconButton({ app.transfers.cancel(now.id) }) { Icon(Icons.Close, "Cancelar", Modifier.size(20.dp)) }
            }
        } else {
            val failed = items.count { it.state == Transfer.State.FAILED }
            val done = items.count { it.state == Transfer.State.DONE }
            Row(Modifier.padding(start = 16.dp, end = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                Icon(
                    if (failed > 0) Icons.Alert else Icons.Check,
                    null,
                    Modifier.size(20.dp),
                    tint = if (failed > 0) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.primary,
                )
                Text(
                    when {
                        failed > 0 -> plural(failed, "arquivo não foi", "arquivos não foram")
                        done == 0 -> "Cancelado"
                        else -> plural(done, "arquivo pronto", "arquivos prontos")
                    },
                    Modifier.weight(1f).padding(horizontal = 12.dp),
                    style = MaterialTheme.typography.bodyMedium,
                )
                TextButton({ open = true }) { Text("Ver") }
                IconButton(app.transfers::clearFinished) { Icon(Icons.Close, "Dispensar", Modifier.size(20.dp)) }
            }
        }
    }
    if (open) {
        ModalBottomSheet({ open = false }) {
            Row(Modifier.padding(start = 20.dp, end = 12.dp), verticalAlignment = Alignment.CenterVertically) {
                Text("Transferências", Modifier.weight(1f), style = MaterialTheme.typography.titleLarge)
                if (items.any { it.finished }) TextButton(app.transfers::clearFinished) { Text("Limpar") }
            }
            LazyColumn(Modifier.navigationBarsPadding().padding(bottom = 12.dp)) {
                items(items.asReversed(), key = { it.id }) { item -> FullItem(app, item) }
            }
        }
    }
}

@Composable
private fun FullItem(app: TEmbedApp, item: Transfer) {
    val context = LocalContext.current
    val uri = if (item.state == Transfer.State.DONE) app.saved[item.id] else null
    val open = {
        try {
            context.startActivity(
                Intent(Intent.ACTION_VIEW).setDataAndType(uri, mimeOf(item.name)).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION),
            )
        } catch (_: ActivityNotFoundException) {
            share(context, uri!!, mimeOf(item.name))
        }
    }
    Column(if (uri != null) Modifier.clickable(onClickLabel = "Abrir", onClick = open) else Modifier) {
        Item(item) {
            if (!item.finished) {
                IconButton({ app.transfers.cancel(item.id) }) { Icon(Icons.Close, "Cancelar", Modifier.size(20.dp)) }
            } else if (uri != null) {
                IconButton({ share(context, uri, mimeOf(item.name)) }) { Icon(Icons.Share, "Compartilhar", Modifier.size(20.dp)) }
            }
        }
    }
}

@Composable
private fun Item(item: Transfer, more: Int = 0, action: @Composable () -> Unit) {
    Row(Modifier.fillMaxWidth().padding(start = 16.dp, end = 4.dp, top = 8.dp, bottom = 8.dp), verticalAlignment = Alignment.CenterVertically) {
        val failed = item.state == Transfer.State.FAILED
        Icon(
            when {
                failed -> Icons.Alert
                item.state == Transfer.State.DONE -> Icons.Check
                item.toBoard -> Icons.Upload
                else -> Icons.Download
            },
            null,
            Modifier.size(20.dp),
            tint = if (failed) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.primary,
        )
        Column(Modifier.weight(1f).padding(horizontal = 12.dp), verticalArrangement = Arrangement.spacedBy(5.dp)) {
            Text(item.name, style = MaterialTheme.typography.bodyMedium, maxLines = 1, overflow = TextOverflow.MiddleEllipsis)
            if (!item.finished) {
                LinearProgressIndicator({ if (item.size > 0) item.done.toFloat() / item.size else 0f }, Modifier.fillMaxWidth())
            }
            Text(
                detail(item) + if (more > 0) " · mais $more na fila" else "",
                style = MaterialTheme.typography.labelMedium,
                color = if (failed) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        action()
    }
}

private fun detail(item: Transfer): String = when (item.state) {
    Transfer.State.WAITING -> "Na fila · ${sizeText(item.size)}"
    Transfer.State.RECONNECTING -> "Reconectando… continua de ${sizeText(item.done)}"
    Transfer.State.MOVING -> listOfNotNull(
        "${sizeText(item.done)} de ${sizeText(item.size)}",
        if (item.bytesPerSecond > 0) "${sizeText(item.bytesPerSecond)}/s" else null,
        if (item.fast) "Wi-Fi" else "Bluetooth",
    ).joinToString(" · ")
    Transfer.State.DONE -> if (item.toBoard) "Guardado em ${item.path}" else "Salvo em Downloads/T-Embed"
    Transfer.State.FAILED -> item.error ?: "Não deu certo."
    Transfer.State.CANCELLED -> "Cancelado"
}
