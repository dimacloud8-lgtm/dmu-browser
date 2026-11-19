package com.dmmstudio.dmu.ui

import android.Manifest
import android.content.pm.PackageManager
import androidx.camera.core.CameraSelector
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.ImageProxy
import androidx.camera.core.Preview
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.FilterChip
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.collectAsState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.LocalLifecycleOwner
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.Overlay
import com.dmmstudio.dmu.core.Counts
import com.dmmstudio.dmu.core.Grade
import com.dmmstudio.dmu.core.PrivacyScore
import com.dmmstudio.dmu.core.QrContent
import com.google.zxing.BarcodeFormat
import com.google.zxing.BinaryBitmap
import com.google.zxing.DecodeHintType
import com.google.zxing.EncodeHintType
import com.google.zxing.MultiFormatReader
import com.google.zxing.PlanarYUVLuminanceSource
import com.google.zxing.common.BitMatrix
import com.google.zxing.common.HybridBinarizer
import com.google.zxing.qrcode.QRCodeWriter
import com.google.zxing.qrcode.decoder.ErrorCorrectionLevel
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean

private fun gradeColor(grade: Grade): Color = when (grade) {
    Grade.A -> Color(0xFF2E9E5B)
    Grade.B -> Color(0xFF7CB342)
    Grade.C -> Color(0xFFF2A900)
    Grade.D -> Color(0xFFEF6C00)
    Grade.F -> Color(0xFFD32F2F)
}

@Composable
private fun ScoreBadge(score: PrivacyScore) {
    Box(
        Modifier.size(40.dp).background(gradeColor(score.grade), RoundedCornerShape(10.dp)),
        contentAlignment = Alignment.Center,
    ) { Text(score.grade.name, color = Color.White, fontSize = 18.sp) }
}

@Composable
private fun StatCard(title: String, counts: Counts, modifier: Modifier = Modifier) {
    Column(modifier.padding(12.dp)) {
        Text(title, style = MaterialTheme.typography.titleSmall)
        Text("${counts.blocked}", fontSize = 30.sp, color = MaterialTheme.colorScheme.primary)
        Text("запитів заблоковано", fontSize = 12.sp)
        Text("Реклама ${counts.ads} · Трекери ${counts.trackers} · Список ${counts.policy}", fontSize = 12.sp)
        Text("Сторонні cookie ${counts.cookies} · Fingerprint ${counts.fingerprint}", fontSize = 12.sp)
        Text("Сторінок ${counts.pages}, без HTTPS ${counts.insecurePages}", fontSize = 12.sp)
    }
}

@Composable
fun PrivacyDashboardScreen(vm: BrowserViewModel) {
    val version by vm.stats.version.collectAsState()
    var month by remember { mutableStateOf(false) }
    val data = remember(version, month) {
        vm.stats.read { s, today ->
            val prefix = if (month) today.take(7) else today
            Triple(s.totalsFor(prefix), s.lastDays(today, 14), s.topSites(prefix, 15))
        }
    }
    val (totals, series, top) = data
    val current = remember(version, vm.selected?.url) { vm.selected?.let { vm.siteScore(it) } }
    var confirmClear by remember { mutableStateOf(false) }

    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Панель приватності", onBack = { vm.overlay = Overlay.None })
        Column(Modifier.weight(1f).fillMaxWidth().verticalScroll(rememberScrollState())) {
            Row(Modifier.padding(horizontal = 12.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                FilterChip(selected = !month, onClick = { month = false }, label = { Text("Сьогодні") })
                FilterChip(selected = month, onClick = { month = true }, label = { Text("Місяць") })
            }
            StatCard(if (month) "Цей місяць" else "Сьогодні", totals, Modifier.fillMaxWidth())
            HorizontalDivider()

            Text("Заблоковано за 14 днів", Modifier.padding(12.dp), style = MaterialTheme.typography.titleSmall)
            val max = (series.maxOfOrNull { it.second.blocked } ?: 0).coerceAtLeast(1)
            val barColor = MaterialTheme.colorScheme.primary
            val track = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.08f)
            Canvas(Modifier.fillMaxWidth().height(90.dp).padding(horizontal = 12.dp)) {
                val slot = size.width / series.size
                series.forEachIndexed { i, (_, c) ->
                    val h = size.height * c.blocked / max
                    drawRect(track, Offset(i * slot + slot * 0.15f, 0f), Size(slot * 0.7f, size.height))
                    drawRect(barColor, Offset(i * slot + slot * 0.15f, size.height - h), Size(slot * 0.7f, h))
                }
            }
            Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp), horizontalArrangement = Arrangement.SpaceBetween) {
                Text(series.first().first.takeLast(5), fontSize = 11.sp)
                Text(series.last().first.takeLast(5), fontSize = 11.sp)
            }
            HorizontalDivider(Modifier.padding(top = 8.dp))

            current?.let { (summary, score) ->
                Text("Поточний сайт", Modifier.padding(12.dp, 12.dp, 12.dp, 4.dp), style = MaterialTheme.typography.titleSmall)
                Row(Modifier.padding(horizontal = 12.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    ScoreBadge(score)
                    Column {
                        Text("Оцінка ${score.value}/100 (за 30 днів)")
                        Text(summary?.site ?: vm.selected?.url.orEmpty(), fontSize = 12.sp)
                    }
                }
                score.reasons.forEach { Text("• $it", Modifier.padding(horizontal = 12.dp), fontSize = 12.sp) }
                HorizontalDivider(Modifier.padding(top = 8.dp))
            }

            Text("Сайти з найбільшою активністю", Modifier.padding(12.dp), style = MaterialTheme.typography.titleSmall)
            if (top.isEmpty()) Text("Даних поки немає", Modifier.padding(horizontal = 12.dp), fontSize = 13.sp)
            top.forEach { site ->
                val score = vm.scoreOf(site)
                Row(Modifier.fillMaxWidth().padding(horizontal = 12.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    ScoreBadge(score)
                    Column(Modifier.weight(1f)) {
                        Text(site.site)
                        Text("заблоковано ${site.counts.blocked} · сторонніх вузлів ${site.thirdParties.size} · cookie ${site.counts.cookies}", fontSize = 12.sp)
                    }
                }
            }
            Text(
                "Лічильники рахуються лише для звичайних вкладок основного профілю. Приватні та Tor-вкладки не записуються.",
                Modifier.padding(12.dp), fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f),
            )
            TextButton(onClick = { confirmClear = true }, modifier = Modifier.padding(horizontal = 8.dp)) { Text("Очистити статистику") }
        }
    }
    if (confirmClear) {
        AlertDialog(
            onDismissRequest = { confirmClear = false },
            title = { Text("Очистити статистику?") },
            confirmButton = { TextButton(onClick = { vm.stats.clear(); confirmClear = false }) { Text("Очистити") } },
            dismissButton = { TextButton(onClick = { confirmClear = false }) { Text("Скасувати") } },
        )
    }
}

// ---------------------------------------------------------------- QR

@Composable
fun QrScreen(vm: BrowserViewModel) {
    var scan by remember { mutableStateOf(true) }
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("QR-код", onBack = { vm.overlay = Overlay.None })
        Row(Modifier.padding(horizontal = 12.dp, vertical = 4.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            FilterChip(selected = scan, onClick = { scan = true }, label = { Text("Сканувати") })
            FilterChip(selected = !scan, onClick = { scan = false }, label = { Text("Створити") })
        }
        if (scan) QrScanner(vm) else QrGenerator(vm)
    }
    vm.qrResult?.let { QrResultDialog(vm, it) }
}

@Composable
private fun QrScanner(vm: BrowserViewModel) {
    val context = LocalContext.current
    var granted by remember {
        mutableStateOf(ContextCompat.checkSelfPermission(context, Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED)
    }
    if (!granted) {
        Column(Modifier.fillMaxSize().padding(24.dp), horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.Center) {
            Text("Для сканування потрібен доступ до камери.")
            Button(
                onClick = { vm.requestRuntimePermissions?.invoke(arrayOf(Manifest.permission.CAMERA)) { granted = it } },
                modifier = Modifier.padding(top = 12.dp),
            ) { Text("Дозволити камеру") }
        }
        return
    }
    val owner = LocalLifecycleOwner.current
    val paused = vm.qrResult != null
    val executor = remember { Executors.newSingleThreadExecutor() }
    val found = remember { AtomicBoolean(false) }
    val previewView = remember { PreviewView(context).apply { implementationMode = PreviewView.ImplementationMode.COMPATIBLE } }

    DisposableEffect(owner) {
        val providerFuture = ProcessCameraProvider.getInstance(context)
        var provider: ProcessCameraProvider? = null
        providerFuture.addListener({
            val p = providerFuture.get()
            provider = p
            val preview = Preview.Builder().build().also { it.surfaceProvider = previewView.surfaceProvider }
            val analysis = ImageAnalysis.Builder()
                .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
                .build()
                .also { a ->
                    a.setAnalyzer(executor, QrAnalyzer { text ->
                        if (found.compareAndSet(false, true)) ContextCompat.getMainExecutor(context).execute { vm.onQrScanned(text) }
                    })
                }
            try {
                p.unbindAll()
                p.bindToLifecycle(owner, CameraSelector.DEFAULT_BACK_CAMERA, preview, analysis)
            } catch (_: Exception) {
                vm.toast("Не вдалося запустити камеру")
            }
        }, ContextCompat.getMainExecutor(context))
        onDispose {
            provider?.unbindAll()
            executor.shutdown()
        }
    }
    // After the result dialog is closed scanning may continue.
    if (!paused) found.set(false)
    AndroidView({ previewView }, Modifier.fillMaxSize())
}

private class QrAnalyzer(private val onFound: (String) -> Unit) : ImageAnalysis.Analyzer {
    private val reader = MultiFormatReader().apply {
        setHints(mapOf(DecodeHintType.POSSIBLE_FORMATS to listOf(BarcodeFormat.QR_CODE), DecodeHintType.TRY_HARDER to true))
    }

    override fun analyze(image: ImageProxy) {
        try {
            val plane = image.planes[0]
            val buffer = plane.buffer
            val bytes = ByteArray(buffer.remaining()).also(buffer::get)
            val source = PlanarYUVLuminanceSource(bytes, plane.rowStride, image.height, 0, 0, image.width, image.height, false)
            onFound(reader.decodeWithState(BinaryBitmap(HybridBinarizer(source))).text)
        } catch (_: Exception) {
            // No code in this frame.
        } finally {
            reader.reset()
            image.close()
        }
    }
}

@Composable
private fun QrGenerator(vm: BrowserViewModel) {
    val source = vm.qrSource(vm.selected)
    if (source == null) {
        Box(Modifier.fillMaxSize().padding(24.dp), contentAlignment = Alignment.Center) {
            Text("Відкрийте звичайну вкладку з вебсторінкою. Для приватних і Tor-вкладок QR не створюється.")
        }
        return
    }
    val matrix: BitMatrix? = remember(source) {
        try {
            QRCodeWriter().encode(
                source, BarcodeFormat.QR_CODE, 0, 0,
                mapOf(EncodeHintType.MARGIN to 1, EncodeHintType.ERROR_CORRECTION to ErrorCorrectionLevel.M, EncodeHintType.CHARACTER_SET to "UTF-8"),
            )
        } catch (_: Exception) {
            null
        }
    }
    Column(Modifier.fillMaxSize().padding(16.dp), horizontalAlignment = Alignment.CenterHorizontally) {
        if (matrix == null) Text("Адреса завелика для QR-коду.")
        else {
            Canvas(Modifier.fillMaxWidth().height(300.dp).padding(8.dp)) {
                drawRect(Color.White)
                val cell = minOf(size.width / matrix.width, size.height / matrix.height)
                val left = (size.width - cell * matrix.width) / 2
                val top = (size.height - cell * matrix.height) / 2
                for (y in 0 until matrix.height) for (x in 0 until matrix.width) {
                    if (matrix[x, y]) drawRect(Color.Black, Offset(left + x * cell, top + y * cell), Size(cell + 0.5f, cell + 0.5f))
                }
            }
        }
        Text(source, Modifier.padding(top = 8.dp), fontSize = 12.sp, maxLines = 3)
        TextButton(onClick = { vm.copyPlain(source) }) { Text("Копіювати посилання") }
    }
}

@Composable
private fun QrResultDialog(vm: BrowserViewModel, result: QrContent) {
    AlertDialog(
        onDismissRequest = { vm.dismissQr() },
        title = {
            Text(
                when (result) {
                    is QrContent.Link -> "Посилання"
                    is QrContent.Text -> "Текст"
                    is QrContent.Unsafe -> "Небезпечний вміст"
                }
            )
        },
        text = {
            Column {
                Text(result.text, maxLines = 8)
                when (result) {
                    is QrContent.Link -> if (result.insecure) Text("Адреса без HTTPS: дані не захищені.", Modifier.padding(top = 8.dp), fontSize = 12.sp, color = MaterialTheme.colorScheme.error)
                    is QrContent.Unsafe -> Text("Схема «${result.scheme}:» не відкривається автоматично. Її можна лише скопіювати.", Modifier.padding(top = 8.dp), fontSize = 12.sp, color = MaterialTheme.colorScheme.error)
                    is QrContent.Text -> Unit
                }
            }
        },
        confirmButton = {
            when (result) {
                is QrContent.Link -> TextButton(onClick = { vm.openQrLink(result.text) }) { Text("Відкрити") }
                is QrContent.Text -> TextButton(onClick = { vm.openQrLink(result.text) }) { Text("Шукати") }
                is QrContent.Unsafe -> Unit
            }
        },
        dismissButton = {
            Row {
                TextButton(onClick = { vm.copyPlain(result.text); vm.dismissQr() }) { Text("Копіювати") }
                TextButton(onClick = { vm.dismissQr() }) { Text("Закрити") }
            }
        },
    )
}
