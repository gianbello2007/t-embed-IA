package io.github.gianbello2007.tembed.ui

import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import android.net.Uri
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ExtendedFloatingActionButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.pulltorefresh.PullToRefreshBox
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import io.github.gianbello2007.tembed.TEmbedApp
import io.github.gianbello2007.tembed.files.PhoneFile
import io.github.gianbello2007.tembed.files.badName
import io.github.gianbello2007.tembed.files.phoneFile
import io.github.gianbello2007.tembed.join
import io.github.gianbello2007.tembed.protocol.BoardClient
import io.github.gianbello2007.tembed.protocol.Entry
import io.github.gianbello2007.tembed.protocol.PutMode
import io.github.gianbello2007.tembed.protocol.Transfer
import java.io.IOException
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

private sealed interface Asking {
    data object NewFolder : Asking
    data class Rename(val entry: Entry) : Asking
    data class Delete(val entry: Entry) : Asking
    data class Clash(val files: List<PhoneFile>, val names: List<String>) : Asking
}

/** The MicroSD of the board. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun FilesScreen(
    app: TEmbedApp,
    board: BoardClient?,
    /** Shared from other apps, waiting for a folder. */
    shared: List<Uri>,
    onSharedDone: () -> Unit,
    snackbar: SnackbarHostState,
) {
    var folder by rememberSaveable { mutableStateOf("/") }
    if (board == null) {
        Column(Modifier.fillMaxSize()) {
            TopBar("Arquivos")
            Message(
                "Sem conexão",
                if (shared.isEmpty()) "Os arquivos do MicroSD aparecem aqui quando o T-Embed conectar."
                else "Conecte o T-Embed para escolher onde guardar.",
                Mood.SLEEPING,
                Modifier.weight(1f),
            )
        }
        return
    }

    val scope = rememberCoroutineScope()
    val context = LocalContext.current
    var entries by remember(board, folder) { mutableStateOf<List<Entry>?>(null) }
    var problem by remember(board, folder) { mutableStateOf<String?>(null) }
    var round by remember { mutableIntStateOf(0) }
    var refreshing by remember { mutableStateOf(false) }
    var chosen by remember { mutableStateOf<Entry?>(null) }
    var asking by remember { mutableStateOf<Asking?>(null) }
    val status by board.status.collectAsStateWithLifecycle()
    val transfers by app.transfers.items.collectAsStateWithLifecycle()
    val sent = transfers.count { it.toBoard && it.state == Transfer.State.DONE }
    val card = status?.card

    LaunchedEffect(board, folder, round, sent, card) {
        try {
            entries = board.list(folder)
            problem = null
        } catch (e: IOException) {
            if (folder != "/" && board.alive && card == true) folder = "/" else problem = e.message
        }
        refreshing = false
    }

    fun act(done: String? = null, block: suspend () -> Unit) {
        scope.launch {
            try {
                block()
                ++round
                if (done != null) snackbar.showSnackbar(done)
            } catch (e: IOException) {
                snackbar.showSnackbar(e.message ?: "Não deu certo.")
            }
        }
    }

    fun send(files: List<PhoneFile>) {
        val here = entries.orEmpty().map { it.name.lowercase() }.toSet()
        val clash = files.filter { it.name.lowercase() in here }
        if (clash.isEmpty()) files.forEach { app.send(it, folder, PutMode.NEW) } else asking = Asking.Clash(files, clash.map { it.name })
    }

    fun send(uris: List<Uri>, after: () -> Unit = {}) {
        scope.launch {
            val files = ArrayList<PhoneFile>()
            for (uri in uris) {
                try {
                    files += withContext(Dispatchers.IO) { phoneFile(context, uri) }
                } catch (e: Exception) {
                    // What another app shares may be anything, or gone.
                    if (e !is IOException && e !is SecurityException && e !is IllegalArgumentException) throw e
                    val why = if (e is IOException && e !is java.io.FileNotFoundException) e.message else null
                    launch { snackbar.showSnackbar(why ?: "O celular não deixou ler um dos arquivos.") }
                }
            }
            send(files)
            after()
        }
    }

    val pick = rememberLauncherForActivityResult(ActivityResultContracts.OpenMultipleDocuments()) { if (it.isNotEmpty()) send(it) }

    BackHandler(folder != "/") { folder = folder.substringBeforeLast('/').ifEmpty { "/" } }

    Box(Modifier.fillMaxSize()) {
        Column(Modifier.fillMaxSize()) {
            TopBar(
                if (folder == "/") "Arquivos" else folder.substringAfterLast('/'),
                if (folder == "/") null else ({ folder = folder.substringBeforeLast('/').ifEmpty { "/" } }),
            ) {
                IconButton({ asking = Asking.NewFolder }) { Icon(Icons.FolderPlus, "Nova pasta") }
            }
            if (folder != "/") Trail(folder) { folder = it }
            PullToRefreshBox(refreshing, {
                refreshing = true
                ++round
            }, Modifier.weight(1f)) {
                val all = entries
                when {
                    problem != null -> Scrolling {
                        Message(
                            if (card == false) "Sem MicroSD" else "Não abriu",
                            if (card == false) "Coloque um cartão no T-Embed para guardar arquivos." else problem.orEmpty(),
                            Mood.SAD,
                        )
                    }
                    all == null -> Unit
                    all.isEmpty() -> Scrolling { Message("Pasta vazia", "Toque em Enviar para trazer arquivos do celular.", Mood.AWAKE) }
                    else -> LazyColumn(
                        Modifier.fillMaxSize(),
                        contentPadding = PaddingValues(top = 4.dp, bottom = 96.dp),
                    ) {
                        items(all, key = { it.name }) { entry ->
                            EntryRow(
                                entry,
                                onClick = { if (entry.folder) folder = join(folder, entry.name) else chosen = entry },
                                onMore = { chosen = entry },
                            )
                        }
                    }
                }
            }
        }
        if (shared.isEmpty()) {
            ExtendedFloatingActionButton(
                onClick = { pick.launch(arrayOf("*/*")) },
                modifier = Modifier.align(Alignment.BottomEnd).padding(16.dp),
                icon = { Icon(Icons.Upload, null) },
                text = { Text("Enviar") },
                containerColor = MaterialTheme.colorScheme.primary,
                contentColor = MaterialTheme.colorScheme.onPrimary,
            )
        } else {
            Surface(
                Modifier.align(Alignment.BottomCenter).fillMaxWidth().padding(12.dp),
                shape = RoundedCornerShape(20.dp),
                color = MaterialTheme.colorScheme.surfaceContainerHighest,
                shadowElevation = 4.dp,
            ) {
                Row(Modifier.padding(start = 18.dp, end = 10.dp, top = 8.dp, bottom = 8.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text(
                        "Guardar ${plural(shared.size, "arquivo", "arquivos")} nesta pasta?",
                        Modifier.weight(1f),
                        style = MaterialTheme.typography.bodyMedium,
                    )
                    TextButton(onSharedDone) { Text("Cancelar") }
                    Button({ send(shared, onSharedDone) }, enabled = entries != null) { Text("Guardar") }
                }
            }
        }
    }

    chosen?.let { entry ->
        ModalBottomSheet({ chosen = null }) {
            Row(Modifier.padding(horizontal = 20.dp, vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                Icon(iconOf(entry), null, Modifier.size(28.dp), tint = MaterialTheme.colorScheme.primary)
                Spacer(Modifier.width(16.dp))
                Column {
                    Text(entry.name, style = MaterialTheme.typography.titleMedium)
                    val detail = detailOf(entry)
                    if (detail.isNotEmpty()) {
                        Text(detail, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
                    }
                }
            }
            Spacer(Modifier.height(8.dp))
            if (!entry.folder) {
                Choice(Icons.Download, "Baixar para o celular") {
                    chosen = null
                    act { withContext(Dispatchers.IO) { app.receive(folder, entry) } }
                }
            }
            Choice(Icons.Pencil, "Mudar o nome") {
                chosen = null
                asking = Asking.Rename(entry)
            }
            Choice(Icons.Trash, "Apagar", danger = true) {
                chosen = null
                asking = Asking.Delete(entry)
            }
            Spacer(Modifier.height(12.dp).navigationBarsPadding())
        }
    }

    when (val ask = asking) {
        null -> Unit
        Asking.NewFolder -> NameDialog("Nova pasta", "", "Criar", { asking = null }) { name -> act { board.makeFolder(join(folder, name)) } }
        is Asking.Rename -> NameDialog("Mudar o nome", ask.entry.name, "Mudar", { asking = null }) { name ->
            if (name != ask.entry.name) act { board.rename(join(folder, ask.entry.name), join(folder, name)) }
        }
        is Asking.Delete -> AlertDialog(
            onDismissRequest = { asking = null },
            title = { Text(if (ask.entry.folder) "Apagar a pasta?" else "Apagar o arquivo?") },
            text = {
                Text(
                    if (ask.entry.folder) "“${ask.entry.name}” e tudo o que está dentro saem do MicroSD. Não dá para desfazer."
                    else "“${ask.entry.name}” sai do MicroSD. Não dá para desfazer.",
                )
            },
            confirmButton = {
                TextButton({
                    asking = null
                    act("Apagado") { board.delete(join(folder, ask.entry.name)) }
                }) { Text("Apagar", color = MaterialTheme.colorScheme.error) }
            },
            dismissButton = { TextButton({ asking = null }) { Text("Cancelar") } },
        )
        is Asking.Clash -> AlertDialog(
            onDismissRequest = { asking = null },
            title = { Text(if (ask.names.size == 1) "Já existe aqui" else "${ask.names.size} já existem aqui") },
            text = { Text(ask.names.take(5).joinToString("\n") + if (ask.names.size > 5) "\n…" else "") },
            confirmButton = {
                TextButton({
                    asking = null
                    ask.files.forEach { app.send(it, folder, PutMode.KEEP_BOTH) }
                }) { Text("Manter os dois") }
            },
            dismissButton = {
                Row {
                    TextButton({ asking = null }) { Text("Cancelar") }
                    TextButton({
                        asking = null
                        ask.files.forEach { app.send(it, folder, PutMode.REPLACE) }
                    }) { Text("Substituir") }
                }
            },
        )
    }
}

/** Something to pull down even with nothing to scroll. */
@Composable
private fun Scrolling(content: @Composable () -> Unit) = Column(
    Modifier.fillMaxSize().verticalScroll(rememberScrollState()),
    verticalArrangement = Arrangement.Center,
) { content() }

@Composable
private fun Trail(folder: String, onGo: (String) -> Unit) {
    val scroll = rememberScrollState()
    LaunchedEffect(folder, scroll.maxValue) { scroll.scrollTo(scroll.maxValue) }
    Row(Modifier.fillMaxWidth().horizontalScroll(scroll).padding(horizontal = 12.dp), verticalAlignment = Alignment.CenterVertically) {
        TextButton({ onGo("/") }) { Text("MicroSD") }
        val parts = folder.trim('/').split('/')
        parts.forEachIndexed { i, part ->
            Icon(Icons.Right, null, Modifier.size(16.dp), tint = MaterialTheme.colorScheme.outline)
            TextButton({ onGo("/" + parts.take(i + 1).joinToString("/")) }, enabled = i < parts.lastIndex) { Text(part) }
        }
    }
}

@Composable
private fun EntryRow(entry: Entry, onClick: () -> Unit, onMore: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().clickable(onClick = onClick).padding(start = 20.dp, end = 6.dp, top = 6.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Icon(
            iconOf(entry),
            if (entry.folder) "Pasta" else null,
            Modifier.size(24.dp),
            tint = if (entry.folder) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurfaceVariant,
        )
        Column(Modifier.weight(1f).padding(horizontal = 16.dp)) {
            Text(entry.name, style = MaterialTheme.typography.bodyLarge, maxLines = 1, overflow = TextOverflow.MiddleEllipsis)
            val detail = detailOf(entry)
            if (detail.isNotEmpty()) {
                Text(detail, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
        }
        IconButton(onMore) { Icon(Icons.More, "Opções de ${entry.name}", tint = MaterialTheme.colorScheme.onSurfaceVariant) }
    }
}

private val dates = DateTimeFormatter.ofPattern("d 'de' MMM 'de' yyyy", ptBr)

private fun detailOf(entry: Entry): String = listOfNotNull(
    if (entry.folder) null else sizeText(entry.size),
    // A board without the right time writes 1980.
    if (entry.modified > 1_577_836_800) dates.format(Instant.ofEpochSecond(entry.modified).atZone(ZoneId.systemDefault())) else null,
).joinToString(" · ")

private fun iconOf(entry: Entry): ImageVector = if (entry.folder) Icons.Folder else when (entry.name.substringAfterLast('.', "").lowercase()) {
    "txt", "md", "pdf", "doc", "docx", "log", "csv" -> Icons.FileText
    "py", "js", "json", "html", "css", "c", "cpp", "h", "ino", "kt", "java", "xml", "yml", "ini" -> Icons.FileCode
    "png", "jpg", "jpeg", "gif", "bmp", "webp", "svg", "heic" -> Icons.FileImage
    "wav", "mp3", "ogg", "m4a", "flac" -> Icons.FileAudio
    else -> Icons.File
}

@Composable
private fun Choice(icon: ImageVector, label: String, danger: Boolean = false, onClick: () -> Unit) {
    val color = if (danger) MaterialTheme.colorScheme.error else MaterialTheme.colorScheme.onSurface
    Row(
        Modifier.fillMaxWidth().clickable(onClick = onClick).padding(horizontal = 22.dp, vertical = 15.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(18.dp),
    ) {
        Icon(icon, null, Modifier.size(22.dp), tint = color)
        Text(label, color = color, style = MaterialTheme.typography.bodyLarge)
    }
}

@Composable
private fun NameDialog(title: String, start: String, action: String, onClose: () -> Unit, onName: (String) -> Unit) {
    // The end (.txt) stays out of the selection.
    val end = start.lastIndexOf('.').takeIf { it > 0 } ?: start.length
    var value by remember { mutableStateOf(TextFieldValue(start, TextRange(0, end))) }
    var tried by remember { mutableStateOf(false) }
    val focus = remember { FocusRequester() }
    val why = badName(value.text.trim())
    fun done() {
        tried = true
        if (why != null) return
        onClose()
        onName(value.text.trim())
    }
    LaunchedEffect(Unit) { focus.requestFocus() }
    AlertDialog(
        onDismissRequest = onClose,
        title = { Text(title) },
        text = {
            OutlinedTextField(
                value,
                { value = it },
                Modifier.fillMaxWidth().focusRequester(focus),
                singleLine = true,
                isError = tried && why != null,
                supportingText = if (tried && why != null) ({ Text(why) }) else null,
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Done),
                keyboardActions = KeyboardActions(onDone = { done() }),
            )
        },
        confirmButton = { TextButton(::done) { Text(action) } },
        dismissButton = { TextButton(onClose) { Text("Cancelar") } },
    )
}
