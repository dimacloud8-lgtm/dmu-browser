package com.dmmstudio.dmu.browser

import android.app.Activity
import android.content.ContentValues
import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Rect
import android.net.Uri
import android.os.Build
import android.os.Environment
import android.os.Handler
import android.os.Looper
import android.provider.MediaStore
import android.view.PixelCopy
import android.view.View
import com.dmmstudio.dmu.core.FileUtils
import java.io.File
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/** Screenshots and "save page" output. Everything is written to shared storage without extra permissions on Android 10+. */
object PageTools {
    private const val ALBUM = "DMU"

    /** Captures the on-screen pixels of [view] (PixelCopy sees hardware-rendered WebView content; draw() is the fallback). */
    fun capture(activity: Activity, view: View, done: (Bitmap?) -> Unit) {
        if (view.width <= 0 || view.height <= 0) return done(null)
        val bitmap = Bitmap.createBitmap(view.width, view.height, Bitmap.Config.ARGB_8888)
        val location = IntArray(2)
        view.getLocationInWindow(location)
        val rect = Rect(location[0], location[1], location[0] + view.width, location[1] + view.height)
        try {
            PixelCopy.request(activity.window, rect, bitmap, { result ->
                done(if (result == PixelCopy.SUCCESS) bitmap else drawFallback(view))
            }, Handler(Looper.getMainLooper()))
        } catch (_: IllegalArgumentException) {
            done(drawFallback(view))
        }
    }

    private fun drawFallback(view: View): Bitmap? = try {
        Bitmap.createBitmap(view.width, view.height, Bitmap.Config.ARGB_8888).also { view.draw(Canvas(it)) }
    } catch (_: Exception) {
        null
    }

    fun stamp(): String = SimpleDateFormat("yyyyMMdd-HHmmss", Locale.US).format(Date())

    fun archiveName(title: String, url: String): String {
        val base = title.ifBlank { url.substringAfter("://").substringBefore('/') }.ifBlank { "page" }
        return FileUtils.sanitizeFileName(base).take(80).ifBlank { "page" } + "-" + stamp() + ".mht"
    }

    /** Returns the content Uri (Android 10+) or null when saved to the app's own folder / failed. Must run off the main thread. */
    fun saveImage(context: Context, bitmap: Bitmap, fileName: String): Pair<Boolean, Uri?> = try {
        if (Build.VERSION.SDK_INT >= 29) {
            val values = ContentValues().apply {
                put(MediaStore.Images.Media.DISPLAY_NAME, fileName)
                put(MediaStore.Images.Media.MIME_TYPE, "image/png")
                put(MediaStore.Images.Media.RELATIVE_PATH, Environment.DIRECTORY_PICTURES + "/" + ALBUM)
                put(MediaStore.Images.Media.IS_PENDING, 1)
            }
            val resolver = context.contentResolver
            val uri = resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values)
            if (uri == null) false to null
            else {
                resolver.openOutputStream(uri)?.use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
                values.clear()
                values.put(MediaStore.Images.Media.IS_PENDING, 0)
                resolver.update(uri, values, null, null)
                true to uri
            }
        } else {
            val dir = context.getExternalFilesDir(Environment.DIRECTORY_PICTURES) ?: context.filesDir
            File(dir, fileName).outputStream().use { bitmap.compress(Bitmap.CompressFormat.PNG, 100, it) }
            true to null
        }
    } catch (_: Exception) {
        false to null
    }

    /** Copies a finished .mht archive into Downloads. Must run off the main thread. */
    fun saveArchive(context: Context, source: File, fileName: String): Boolean = try {
        if (Build.VERSION.SDK_INT >= 29) {
            val values = ContentValues().apply {
                put(MediaStore.Downloads.DISPLAY_NAME, fileName)
                put(MediaStore.Downloads.MIME_TYPE, "multipart/related")
                put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS)
                put(MediaStore.Downloads.IS_PENDING, 1)
            }
            val resolver = context.contentResolver
            val uri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values)
            if (uri == null) false
            else {
                resolver.openOutputStream(uri)?.use { out -> source.inputStream().use { it.copyTo(out) } }
                values.clear()
                values.put(MediaStore.Downloads.IS_PENDING, 0)
                resolver.update(uri, values, null, null)
                true
            }
        } else {
            val dir = context.getExternalFilesDir(Environment.DIRECTORY_DOWNLOADS) ?: context.filesDir
            source.copyTo(File(dir, fileName), overwrite = false)
            true
        }
    } catch (_: Exception) {
        false
    }
}
