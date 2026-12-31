package io.github.gianbello2007.tembed.files

import android.content.ContentValues
import android.content.Context
import android.net.Uri
import android.os.Environment
import android.provider.MediaStore
import android.provider.OpenableColumns
import android.webkit.MimeTypeMap
import io.github.gianbello2007.tembed.protocol.Source
import io.github.gianbello2007.tembed.protocol.Target
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream

/** A file chosen on the phone. */
class PhoneFile(val name: String, val source: Source)

/** Reads the name and the size; a file of unknown size is copied first. */
fun phoneFile(context: Context, uri: Uri): PhoneFile {
    var name: String? = null
    var size = -1L
    context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE), null, null, null)?.use {
        if (it.moveToFirst()) {
            name = it.getString(0)
            if (!it.isNull(1)) size = it.getLong(1)
        }
    }
    val clean = cardName(name ?: uri.lastPathSegment ?: "arquivo")
    val counted = if (size > 0) size else -1
    if (counted < 0) {
        val copy = File.createTempFile("envio", null, context.cacheDir)
        copy.deleteOnExit()
        context.contentResolver.openInputStream(uri).orThrow().use { from -> copy.outputStream().use { from.copyTo(it) } }
        return PhoneFile(clean, object : Source {
            override val size = copy.length()
            override fun open(): InputStream = copy.inputStream()
        })
    }
    if (counted > 0xFFFF_FFFFL) throw IOException("$clean é maior do que 4 GB, o limite do cartão.")
    return PhoneFile(clean, object : Source {
        override val size = counted
        override fun open(): InputStream = context.contentResolver.openInputStream(uri).orThrow()
    })
}

private fun InputStream?.orThrow() = this ?: throw IOException("Não deu para ler o arquivo no celular.")

/** The rules of the card (Paths.cpp): what cannot be in a name becomes "_". */
fun cardName(name: String): String {
    val clean = name.map { if (it < ' ' || it == '\u007F' || it in "/\\:*?\"<>|") '_' else it }.joinToString("").trim().trimEnd('.', ' ')
    val dot = clean.lastIndexOf('.')
    val end = if (dot > 0 && clean.length - dot <= 10) clean.substring(dot) else ""
    var stem = clean.removeSuffix(end)
    while ((stem + end).toByteArray().size > 96) stem = stem.dropLast(if (stem.last().isLowSurrogate()) 2 else 1)
    return (stem + end).ifEmpty { "arquivo" }
}

/** Why a name typed by the person does not work, or null. */
fun badName(name: String): String? = when {
    name.isBlank() -> "Escreva um nome."
    name.toByteArray().size > 96 -> "O nome é comprido demais."
    name.any { it < ' ' || it in "/\\:*?\"<>|" } -> "O nome não pode ter / \\ : * ? \" < > |"
    name == "." || name == ".." || name.endsWith('.') || name.endsWith(' ') -> "O nome não pode terminar com ponto ou espaço."
    else -> null
}

fun mimeOf(name: String): String =
    MimeTypeMap.getSingleton().getMimeTypeFromExtension(name.substringAfterLast('.', "").lowercase()) ?: "application/octet-stream"

/** A new file in Downloads/T-Embed; others only see it when it is whole. */
class DownloadsTarget(private val context: Context, name: String) : Target {
    val uri: Uri = context.contentResolver.insert(
        MediaStore.Downloads.EXTERNAL_CONTENT_URI,
        ContentValues().apply {
            put(MediaStore.MediaColumns.DISPLAY_NAME, name)
            put(MediaStore.MediaColumns.MIME_TYPE, mimeOf(name))
            put(MediaStore.MediaColumns.RELATIVE_PATH, "${Environment.DIRECTORY_DOWNLOADS}/T-Embed")
            put(MediaStore.MediaColumns.IS_PENDING, 1)
        },
    ) ?: throw IOException("O celular não deixou criar o arquivo.")

    private var out: OutputStream? = null
    override var at = 0L
        private set

    private fun stream(): OutputStream = out ?: (
        context.contentResolver.openOutputStream(uri, "wt") ?: throw IOException("O celular não deixou gravar o arquivo.")
        ).also { out = it }

    override fun write(data: ByteArray) {
        stream().write(data)
        at += data.size
    }

    override fun reset() {
        out?.close()
        out = null
        at = 0
    }

    override fun finish() {
        stream().close()
        context.contentResolver.update(uri, ContentValues().apply { put(MediaStore.MediaColumns.IS_PENDING, 0) }, null, null)
    }

    override fun discard() {
        runCatching { out?.close() }
        runCatching { context.contentResolver.delete(uri, null, null) }
    }
}
