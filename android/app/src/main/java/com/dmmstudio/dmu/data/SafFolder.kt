package com.dmmstudio.dmu.data

import android.content.ContentResolver
import android.net.Uri
import android.provider.DocumentsContract
import java.io.ByteArrayOutputStream
import java.io.IOException

/** Файл у папці, яку користувач обрав через Storage Access Framework: застосунок не отримує широкого доступу до сховища. */
class SafFolder(private val resolver: ContentResolver, private val tree: Uri) {
    private val rootDocId: String = DocumentsContract.getTreeDocumentId(tree)

    private fun find(name: String): Uri? {
        val children = DocumentsContract.buildChildDocumentsUriUsingTree(tree, rootDocId)
        val projection = arrayOf(DocumentsContract.Document.COLUMN_DOCUMENT_ID, DocumentsContract.Document.COLUMN_DISPLAY_NAME)
        resolver.query(children, projection, null, null, null)?.use { cursor ->
            while (cursor.moveToNext()) {
                if (cursor.getString(1) == name) return DocumentsContract.buildDocumentUriUsingTree(tree, cursor.getString(0))
            }
        }
        return null
    }

    /** null — файлу ще немає. Помилки доступу й завеликий файл — [IOException]/[SecurityException]. */
    fun read(name: String, maxBytes: Int): ByteArray? {
        val uri = find(name) ?: return null
        val input = resolver.openInputStream(uri) ?: throw IOException("Не вдалося відкрити файл у папці")
        input.use { stream ->
            val out = ByteArrayOutputStream()
            val buffer = ByteArray(16 * 1024)
            while (true) {
                val n = stream.read(buffer)
                if (n < 0) break
                out.write(buffer, 0, n)
                if (out.size() > maxBytes) throw IOException("Файл синхронізації завеликий")
            }
            return out.toByteArray()
        }
    }

    fun write(name: String, bytes: ByteArray) {
        val uri = find(name)
            ?: DocumentsContract.createDocument(resolver, DocumentsContract.buildDocumentUriUsingTree(tree, rootDocId), "application/octet-stream", name)
            ?: throw IOException("Не вдалося створити файл у папці")
        val output = resolver.openOutputStream(uri, "wt") ?: throw IOException("Не вдалося записати файл у папку")
        output.use { it.write(bytes) }
    }
}
