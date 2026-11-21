package com.dmmstudio.dmu.ui

import android.graphics.BitmapFactory
import android.graphics.ImageDecoder
import android.graphics.Matrix
import android.graphics.drawable.AnimatedImageDrawable
import android.graphics.drawable.BitmapDrawable
import android.graphics.drawable.Drawable
import android.os.Build
import android.view.View
import android.widget.ImageView
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.Checkbox
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Slider
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.blur
import androidx.compose.ui.draw.clip
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.foundation.gestures.detectDragGestures
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.viewinterop.AndroidView
import com.dmmstudio.dmu.core.BackgroundFit
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.dmmstudio.dmu.R
import com.dmmstudio.dmu.browser.BrowserViewModel
import com.dmmstudio.dmu.browser.Overlay
import com.dmmstudio.dmu.browser.ShotResult
import com.dmmstudio.dmu.core.Backgrounds
import com.dmmstudio.dmu.core.Settings
import kotlin.math.roundToInt

// ---------- backgrounds and presets ----------

fun backgroundRes(id: String, thumbnail: Boolean = false): Int? = when (id) {
    "neon_shield" -> if (thumbnail) R.drawable.th_neon_shield else R.drawable.bg_neon_shield
    "app_icon" -> if (thumbnail) R.drawable.th_app_icon else R.drawable.bg_app_icon
    "cyber_grid" -> if (thumbnail) R.drawable.th_cyber_grid else R.drawable.bg_cyber_grid
    "aurora" -> if (thumbnail) R.drawable.th_aurora else R.drawable.bg_aurora
    "circuit" -> if (thumbnail) R.drawable.th_circuit else R.drawable.bg_circuit
    "dawn" -> if (thumbnail) R.drawable.th_dawn else R.drawable.bg_dawn
    // Animated backgrounds are drawn by AnimatedBackground; only their thumbnails are files.
    "anim_aurora" -> if (thumbnail) R.drawable.th_anim_aurora else null
    "anim_stars" -> if (thumbnail) R.drawable.th_anim_stars else null
    "anim_grid" -> if (thumbnail) R.drawable.th_anim_grid else null
    "anim_waves" -> if (thumbnail) R.drawable.th_anim_waves else null
    else -> null
}

/** Backgrounds whose artwork already contains the DMU logo in the upper half. */
val logoBackgrounds: Set<String> = setOf("neon_shield", "app_icon")

private class BgOption(val id: String, val title: String)

private val bgOptions = listOf(
    BgOption("none", "Без фону"), BgOption("neon_shield", "Неоновий щит"), BgOption("app_icon", "Орбіта DMU"),
    BgOption("cyber_grid", "Кібер-сітка"), BgOption("aurora", "Полярне сяйво"), BgOption("circuit", "Схема"),
    BgOption("dawn", "Світанок"),
    BgOption("anim_aurora", "Живе сяйво ▶"), BgOption("anim_stars", "Зоряний політ ▶"),
    BgOption("anim_grid", "Рухома сітка ▶"), BgOption("anim_waves", "Хвилі ▶"),
)

private class ThemePreset(val title: String, val mode: String, val accent: String, val background: String)

private val presets = listOf(
    ThemePreset("Неоновий щит", "dark", "#2f6df6", "neon_shield"),
    ThemePreset("Орбіта DMU", "dark", "#00b0ff", "app_icon"),
    ThemePreset("Кібер-сітка", "dark", "#ff3ea5", "cyber_grid"),
    ThemePreset("Полярне сяйво", "dark", "#1de9b6", "aurora"),
    ThemePreset("Схема", "dark", "#2f6df6", "circuit"),
    ThemePreset("Світанок", "light", "#2f6df6", "dawn"),
    ThemePreset("Живе сяйво ▶", "dark", "#1de9b6", "anim_aurora"),
    ThemePreset("Рухома сітка ▶", "dark", "#ff3ea5", "anim_grid"),
)

private val accentChoices = listOf("#2f6df6", "#00b0ff", "#1de9b6", "#0b8043", "#ff3ea5", "#e8710a", "#7b1fa2", "#d93025")

fun backgroundAvailable(vm: BrowserViewModel, s: Settings): Boolean = when (s.startBackground) {
    "none" -> false
    "custom" -> vm.backgroundImagePath() != null
    in Backgrounds.animatedIds -> true
    else -> backgroundRes(s.startBackground) != null
}

/** Draws the chosen background (with the dimming layer) and the [content] on top of it. */
@Composable
fun ThemedBackground(vm: BrowserViewModel, s: Settings, modifier: Modifier = Modifier, content: @Composable BoxScope.() -> Unit) {
    Box(modifier) {
        if (backgroundAvailable(vm, s)) {
            if (s.startBackground in Backgrounds.animatedIds) {
                AnimatedBackground(s.startBackground, Modifier.matchParentSize())
            } else if (s.startBackground == "custom") {
                val path = remember(vm.backgroundVersion, s.backgroundImage) { vm.backgroundImagePath() }
                if (path != null) CustomBackgroundImage(path, s, Modifier.matchParentSize())
            } else {
                backgroundRes(s.startBackground)?.let { BuiltInBackgroundImage(it, s, Modifier.matchParentSize()) }
            }
            val light = s.startBackground in Backgrounds.lightIds
            val overlay = if (light) Color.White else Color.Black
            Box(Modifier.matchParentSize().background(overlay.copy(alpha = (s.backgroundDim / 100f) * (if (light) 0.5f else 1f))))
        }
        content()
    }
}


/** Декодує власне зображення; анімація (GIF/WebP) повертається як [AnimatedImageDrawable] (Android 9+). */
private fun loadBackgroundDrawable(path: String): Drawable? = try {
    if (Build.VERSION.SDK_INT >= 28) {
        ImageDecoder.decodeDrawable(ImageDecoder.createSource(java.io.File(path))) { decoder, info, _ ->
            var sample = 1
            while (info.size.width / sample > 2_048 || info.size.height / sample > 2_048) sample *= 2
            decoder.setTargetSampleSize(sample)
        }
    } else {
        val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeFile(path, bounds)
        var sample = 1
        while (bounds.outWidth / sample > 2_048 || bounds.outHeight / sample > 2_048) sample *= 2
        BitmapFactory.decodeFile(path, BitmapFactory.Options().apply { inSampleSize = sample })?.let { BitmapDrawable(null, it) }
    }
} catch (_: Exception) {
    null
}

/**
 * Власне зображення (звичайне або анімоване) за правилами підгонки з налаштувань: режим, масштаб, фокус, розмиття.
 * Розміщення дає чиста функція [BackgroundFit.layout] — ті самі правила, що й у Windows-версії.
 */
@Composable
fun CustomBackgroundImage(path: String, s: Settings, modifier: Modifier = Modifier) {
    val drawable = remember(path) { loadBackgroundDrawable(path) } ?: return
    FittedDrawable(drawable, s, modifier)
}

/** Вбудований фон із ресурсів: ті самі підгонка, масштаб, зсув і розмиття, що й для власного зображення. */
@Composable
fun BuiltInBackgroundImage(@androidx.annotation.DrawableRes res: Int, s: Settings, modifier: Modifier = Modifier) {
    val context = androidx.compose.ui.platform.LocalContext.current
    val drawable = remember(res) { androidx.core.content.ContextCompat.getDrawable(context, res)?.constantState?.newDrawable()?.mutate() } ?: return
    FittedDrawable(drawable, s, modifier)
}

@Composable
private fun FittedDrawable(drawable: Drawable, s: Settings, modifier: Modifier) {
    DisposableEffect(drawable) {
        (drawable as? AnimatedImageDrawable)?.apply { repeatCount = AnimatedImageDrawable.REPEAT_INFINITE; start() }
        onDispose { (drawable as? AnimatedImageDrawable)?.stop() }
    }
    // розмиття збільшує шар, щоб по краях не з'являлася прозора смуга
    val zoom = if (s.backgroundBlur > 0) maxOf(s.backgroundZoom, 106) else s.backgroundZoom
    AndroidView(
        modifier = if (s.backgroundBlur > 0) modifier.blur(s.backgroundBlur.dp) else modifier,
        factory = { context -> ImageView(context).apply { scaleType = ImageView.ScaleType.MATRIX } },
        update = { view ->
            view.setImageDrawable(drawable)
            fun place() {
                val w = drawable.intrinsicWidth
                val h = drawable.intrinsicHeight
                val p = BackgroundFit.layout(w, h, view.width, view.height, s.backgroundFit, zoom, s.backgroundPosX, s.backgroundPosY)
                if (w > 0 && h > 0 && view.width > 0) {
                    view.imageMatrix = Matrix().apply { setScale(p.width / w, p.height / h); postTranslate(p.left, p.top) }
                }
            }
            (view.tag as? View.OnLayoutChangeListener)?.let(view::removeOnLayoutChangeListener)
            val listener = View.OnLayoutChangeListener { _, _, _, _, _, _, _, _, _ -> place() }
            view.tag = listener
            view.addOnLayoutChangeListener(listener)
            place()
        },
    )
}

/** Мініатюра файлу бібліотеки (перший кадр анімації). */
@Composable
private fun LibraryThumb(file: java.io.File) {
    val bitmap = remember(file.path) {
        BitmapFactory.decodeFile(file.path, BitmapFactory.Options().apply { inSampleSize = 8 })?.asImageBitmap()
    }
    if (bitmap != null) Image(bitmap, null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
    else Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.surfaceVariant))
}

/** Підгонка вибраного власного зображення: попередній перегляд (перетягування — зсув), режим, масштаб, розмиття. */
@Composable
private fun BackgroundEditor(vm: BrowserViewModel, s: Settings) {
    val modeNames = mapOf("cover" to "Заповнити", "contain" to "Вмістити", "stretch" to "Розтягнути", "center" to "По центру")
    val custom = s.startBackground == "custom"
    val path = if (custom) vm.backgroundImagePath() else null
    val builtIn = if (custom) null else backgroundRes(s.startBackground)
    val context = androidx.compose.ui.platform.LocalContext.current
    SectionTitle("Підгонка фону")
    if (path != null || builtIn != null) {
        var size by remember { mutableStateOf(androidx.compose.ui.unit.IntSize.Zero) }
        Box(
            Modifier.padding(horizontal = 16.dp).width(160.dp).height(284.dp).clip(RoundedCornerShape(14.dp))
                .border(1.dp, Color.Gray, RoundedCornerShape(14.dp))
                .onSizeChanged { size = it }
                .pointerInput(path, builtIn, s.backgroundFit, s.backgroundZoom) {
                    detectDragGestures { change, drag ->
                        change.consume()
                        val bmp = BitmapFactory.Options().apply { inJustDecodeBounds = true }.also {
                            if (path != null) BitmapFactory.decodeFile(path, it) else BitmapFactory.decodeResource(context.resources, builtIn!!, it)
                        }
                        val p = BackgroundFit.layout(bmp.outWidth, bmp.outHeight, size.width, size.height, s.backgroundFit, s.backgroundZoom, 50, 50)
                        val extraX = p.width - size.width
                        val extraY = p.height - size.height
                        // картинка слідує за пальцем: рух праворуч відкриває її ліву частину
                        vm.updateSettings {
                            it.copy(
                                backgroundPosX = if (extraX > 1f) (it.backgroundPosX - drag.x * 100f / extraX).roundToInt().coerceIn(0, 100) else it.backgroundPosX,
                                backgroundPosY = if (extraY > 1f) (it.backgroundPosY - drag.y * 100f / extraY).roundToInt().coerceIn(0, 100) else it.backgroundPosY,
                            )
                        }
                    }
                },
        ) {
            if (path != null) CustomBackgroundImage(path, s, Modifier.matchParentSize())
            else BuiltInBackgroundImage(builtIn!!, s, Modifier.matchParentSize())
            Box(Modifier.matchParentSize().background(Color.Black.copy(alpha = s.backgroundDim / 100f)))
        }
        Text("Перетягніть зображення, щоб зсунути його.", Modifier.padding(start = 16.dp, top = 4.dp), fontSize = 12.sp)
    }
    Row(Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 8.dp)) {
        BackgroundFit.modes.forEach { mode ->
            TextButton(onClick = { vm.updateSettings { it.copy(backgroundFit = mode) } }) {
                Text(modeNames.getValue(mode), color = if (s.backgroundFit == mode) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface)
            }
        }
    }
    Text("Масштаб: ${s.backgroundZoom}%", Modifier.padding(start = 16.dp), fontSize = 14.sp)
    Slider(
        value = s.backgroundZoom.toFloat(), onValueChange = { v -> vm.updateSettings { it.copy(backgroundZoom = v.roundToInt()) } },
        valueRange = 100f..300f, modifier = Modifier.padding(horizontal = 16.dp),
    )
    Text("Зсув по горизонталі: ${s.backgroundPosX}%", Modifier.padding(start = 16.dp), fontSize = 14.sp)
    Slider(
        value = s.backgroundPosX.toFloat(), onValueChange = { v -> vm.updateSettings { it.copy(backgroundPosX = v.roundToInt()) } },
        valueRange = 0f..100f, modifier = Modifier.padding(horizontal = 16.dp),
    )
    Text("Зсув по вертикалі: ${s.backgroundPosY}%", Modifier.padding(start = 16.dp), fontSize = 14.sp)
    Slider(
        value = s.backgroundPosY.toFloat(), onValueChange = { v -> vm.updateSettings { it.copy(backgroundPosY = v.roundToInt()) } },
        valueRange = 0f..100f, modifier = Modifier.padding(horizontal = 16.dp),
    )
    Text(
        "Розмиття: ${s.backgroundBlur} dp" + if (Build.VERSION.SDK_INT < 31) " (потрібен Android 12+)" else "",
        Modifier.padding(start = 16.dp), fontSize = 14.sp,
    )
    Slider(
        value = s.backgroundBlur.toFloat(), onValueChange = { v -> vm.updateSettings { it.copy(backgroundBlur = v.roundToInt()) } },
        valueRange = 0f..20f, modifier = Modifier.padding(horizontal = 16.dp), enabled = Build.VERSION.SDK_INT >= 31,
    )
    Row(Modifier.padding(horizontal = 8.dp)) {
        TextButton(onClick = {
            vm.updateSettings { it.copy(backgroundFit = "cover", backgroundZoom = 100, backgroundPosX = 50, backgroundPosY = 50, backgroundBlur = 0) }
        }) { Text("Скинути") }
        TextButton(onClick = { vm.rotateBackground(s.backgroundImage, 90) }, enabled = custom && s.backgroundImage.isNotEmpty()) { Text("Повернути ⟳") }
        TextButton(onClick = { vm.deleteBackground(s.backgroundImage) }, enabled = custom && s.backgroundImage.isNotEmpty()) { Text("Видалити") }
    }
}

@Composable
private fun SectionTitle(text: String) {
    Text(text, Modifier.padding(start = 16.dp, top = 20.dp, bottom = 6.dp), color = MaterialTheme.colorScheme.primary, style = MaterialTheme.typography.titleSmall)
}

@Composable
private fun Tile(title: String, selected: Boolean, onClick: () -> Unit, image: @Composable BoxScope.() -> Unit) {
    val border = if (selected) BorderStroke(3.dp, MaterialTheme.colorScheme.primary) else BorderStroke(1.dp, MaterialTheme.colorScheme.onSurface.copy(alpha = 0.2f))
    Box(
        Modifier.width(92.dp).height(164.dp).clip(RoundedCornerShape(14.dp)).border(border, RoundedCornerShape(14.dp)).clickable(onClick = onClick),
        contentAlignment = Alignment.BottomCenter,
    ) {
        image()
        Text(
            title, Modifier.fillMaxWidth().background(Color.Black.copy(alpha = 0.55f)).padding(horizontal = 4.dp, vertical = 5.dp),
            color = Color.White, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis,
        )
    }
}

@Composable
fun AppearanceScreen(vm: BrowserViewModel, s: Settings) {
    val picker = rememberLauncherForActivityResult(ActivityResultContracts.GetContent()) { uri -> if (uri != null) vm.importBackground(uri) }
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Оформлення", onBack = { vm.overlay = Overlay.None })
        Column(Modifier.weight(1f).fillMaxWidth().verticalScroll(rememberScrollState())) {
            SectionTitle("Готові теми")
            Row(Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 12.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                presets.forEach { p ->
                    val active = s.themeMode == p.mode && s.accentColor.equals(p.accent, true) && s.startBackground == p.background
                    Tile(p.title, active, { vm.applyTheme(p.mode, p.accent, p.background) }) {
                        backgroundRes(p.background, thumbnail = true)?.let { Image(painterResource(it), null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop) }
                    }
                }
            }

            SectionTitle("Режим")
            Row(Modifier.padding(horizontal = 8.dp)) {
                listOf("system" to "Системна", "light" to "Світла", "dark" to "Темна").forEach { (mode, label) ->
                    TextButton(onClick = { vm.updateSettings { it.copy(themeMode = mode) } }) {
                        Text(label, color = if (s.themeMode == mode) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.onSurface)
                    }
                }
            }

            SectionTitle("Колір акценту")
            Row(Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                accentChoices.forEach { hex ->
                    val selected = s.accentColor.equals(hex, true)
                    Box(
                        Modifier.size(34.dp).clip(CircleShape).background(parseAccent(hex))
                            .border(if (selected) 3.dp else 1.dp, if (selected) MaterialTheme.colorScheme.onSurface else Color.Gray, CircleShape)
                            .clickable { vm.updateSettings { it.copy(accentColor = hex) } },
                    )
                }
            }

            SectionTitle("Фон стартової сторінки")
            Row(Modifier.horizontalScroll(rememberScrollState()).padding(horizontal = 12.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                bgOptions.forEach { o ->
                    Tile(o.title, s.startBackground == o.id, { vm.updateSettings { it.copy(startBackground = o.id) } }) {
                        val res = backgroundRes(o.id, thumbnail = true)
                        if (res != null) Image(painterResource(res), null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
                        else Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.surfaceVariant))
                    }
                }
                vm.backgroundLibrary().forEach { name ->
                    val file = vm.backgroundFile(name)
                    if (file != null) {
                        Tile(
                            if (name.endsWith(".gif") || name.endsWith(".webp")) "▶ Анімація" else "Моє фото",
                            s.startBackground == "custom" && s.backgroundImage == name,
                            { vm.selectBackground(name) },
                        ) { LibraryThumb(file) }
                    }
                }
                Tile("Додати…", false, { picker.launch("image/*") }) {
                    Box(Modifier.fillMaxSize().background(MaterialTheme.colorScheme.surfaceVariant), contentAlignment = Alignment.Center) { Text("＋", fontSize = 30.sp) }
                }
            }
            Text("Затемнення фону: ${s.backgroundDim}%", Modifier.padding(start = 16.dp, top = 12.dp), fontSize = 14.sp)
            Slider(
                value = s.backgroundDim.toFloat(), onValueChange = { v -> vm.updateSettings { it.copy(backgroundDim = (v / 5).roundToInt() * 5) } },
                valueRange = 0f..80f, modifier = Modifier.padding(horizontal = 16.dp),
            )
            if (s.startBackground == "custom" || (s.startBackground !in Backgrounds.animatedIds && backgroundRes(s.startBackground) != null)) BackgroundEditor(vm, s)

            SectionTitle("Масштаб")
            Text("Масштаб тексту за замовчуванням: ${s.textZoom}%", Modifier.padding(start = 16.dp), fontSize = 14.sp)
            Slider(
                value = s.textZoom.toFloat(), onValueChange = { v -> vm.updateSettings { it.copy(textZoom = (v / 10).roundToInt() * 10) } },
                valueRange = 50f..200f, modifier = Modifier.padding(horizontal = 16.dp),
            )
            Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
                Column(Modifier.weight(1f)) {
                    Text("Масштабування жестами")
                    Text("Щіпок двома пальцями працює навіть на сторінках, що його забороняють. Діє для нових вкладок.", fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
                }
                Switch(checked = s.forceZoom, onCheckedChange = { v -> vm.updateSettings { it.copy(forceZoom = v) } })
            }
        }
    }
}

// ---------- cookies and site data ----------

private fun formatSize(bytes: Long): String = when {
    bytes >= 1_048_576 -> "%.1f МБ".format(bytes / 1_048_576.0)
    bytes >= 1_024 -> "%.0f КБ".format(bytes / 1_024.0)
    else -> "$bytes Б"
}

@Composable
fun SiteDataScreen(vm: BrowserViewModel) {
    LaunchedEffect(Unit) { vm.refreshSiteData() }
    var confirm by remember { mutableStateOf<String?>(null) }
    val tab = vm.selected
    val host = tab?.url?.let { com.dmmstudio.dmu.core.ParsedUrl.parse(it)?.host }.orEmpty()
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Cookie та дані сайтів", onBack = { vm.overlay = Overlay.None })
        LazyColumn(Modifier.fillMaxSize()) {
            item {
                Text(
                    if (host.isEmpty()) "Відкрийте сторінку, щоб побачити її cookie." else "Поточний сайт: $host",
                    Modifier.padding(16.dp), style = MaterialTheme.typography.titleSmall,
                )
            }
            items(vm.siteCookies, key = { "c:$it" }) { name ->
                Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text(name, Modifier.weight(1f), maxLines = 1, overflow = TextOverflow.Ellipsis)
                    TextButton(onClick = { vm.deleteSiteCookie(name) }) { Text("✕") }
                }
            }
            item {
                if (vm.siteCookies.isNotEmpty()) TextButton(onClick = { vm.deleteSiteCookies() }, modifier = Modifier.padding(horizontal = 8.dp)) { Text("Видалити всі cookie цього сайту (${vm.siteCookies.size})") }
                HorizontalDivider(Modifier.padding(top = 8.dp))
                Text("Дані сайтів (localStorage, IndexedDB тощо)", Modifier.padding(16.dp), style = MaterialTheme.typography.titleSmall)
                if (vm.siteOrigins.isEmpty()) Text("Немає збережених даних", Modifier.padding(horizontal = 16.dp), fontSize = 13.sp)
            }
            items(vm.siteOrigins, key = { "o:" + it.origin }) { site ->
                Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
                    Column(Modifier.weight(1f)) {
                        Text(site.origin, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        Text(formatSize(site.usage), fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
                    }
                    TextButton(onClick = { vm.deleteSiteOrigin(site.origin) }) { Text("✕") }
                }
            }
            item {
                HorizontalDivider(Modifier.padding(top = 8.dp))
                Text(
                    "Android не дозволяє переглядати cookie інших сайтів. Їх можна лише видалити всі разом.",
                    Modifier.padding(16.dp), fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.7f),
                )
                Row(Modifier.padding(horizontal = 16.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    Button(onClick = { confirm = "cookies" }) { Text("Усі cookie") }
                    Button(onClick = { confirm = "storage" }) { Text("Усі дані сайтів") }
                }
                TextButton(onClick = { vm.clearDataDialog = true }, modifier = Modifier.padding(8.dp)) { Text("Очистити дані перегляду…") }
            }
        }
    }
    confirm?.let { kind ->
        AlertDialog(
            onDismissRequest = { confirm = null },
            title = { Text(if (kind == "cookies") "Видалити всі cookie?" else "Видалити всі дані сайтів?") },
            text = { Text("Вас буде виведено з облікових записів на сайтах. Дію не можна скасувати.") },
            confirmButton = {
                TextButton(onClick = {
                    vm.clearBrowsingData(false, 0L, cookies = kind == "cookies", cache = false, siteData = kind == "storage", permissions = false)
                    confirm = null
                }) { Text("Видалити") }
            },
            dismissButton = { TextButton(onClick = { confirm = null }) { Text("Скасувати") } },
        )
    }
}

// ---------- profiles ----------

@Composable
fun ProfilesScreen(vm: BrowserViewModel, s: Settings) {
    var name by remember { mutableStateOf("") }
    var deleteTarget by remember { mutableStateOf<String?>(null) }
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Профілі", onBack = { vm.overlay = Overlay.None })
        Column(Modifier.weight(1f).fillMaxWidth().verticalScroll(rememberScrollState())) {
            Text(
                "Профіль — окремі cookie, кеш і дані сайтів: так можна одночасно бути в різних облікових записах. " +
                    "У вкладках профілю історія не записується, а самі вкладки не відновлюються після перезапуску.",
                Modifier.padding(16.dp), fontSize = 13.sp,
            )
            Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
                Text("Основний", Modifier.weight(1f), style = MaterialTheme.typography.titleSmall)
                TextButton(onClick = { vm.openProfileTab("") }) { Text("Нова вкладка") }
            }
            s.profiles.forEach { profile ->
                HorizontalDivider()
                Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp), verticalAlignment = Alignment.CenterVertically) {
                    Text(profile, Modifier.weight(1f), style = MaterialTheme.typography.titleSmall)
                    TextButton(onClick = { vm.openProfileTab(profile) }) { Text("Нова вкладка") }
                    TextButton(onClick = { deleteTarget = profile }) { Text("Видалити") }
                }
            }
            HorizontalDivider(Modifier.padding(top = 8.dp))
            OutlinedTextField(
                value = name, onValueChange = { name = it.take(32) }, singleLine = true,
                label = { Text("Назва нового профілю (A–Z, 0–9, _ -)") },
                modifier = Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 12.dp),
            )
            Button(onClick = { if (vm.createProfile(name)) name = "" }, modifier = Modifier.padding(horizontal = 16.dp)) { Text("Створити профіль") }
        }
    }
    deleteTarget?.let { profile ->
        AlertDialog(
            onDismissRequest = { deleteTarget = null },
            title = { Text("Видалити профіль «$profile»?") },
            text = { Text("Його вкладки буде закрито, а cookie та дані сайтів видалено.") },
            confirmButton = { TextButton(onClick = { vm.deleteProfile(profile); deleteTarget = null }) { Text("Видалити") } },
            dismissButton = { TextButton(onClick = { deleteTarget = null }) { Text("Скасувати") } },
        )
    }
}

// ---------- passwords ----------

@Composable
fun PasswordsScreen(vm: BrowserViewModel, s: Settings) {
    var addDialog by remember { mutableStateOf(false) }
    var confirmClear by remember { mutableStateOf(false) }
    var revealed by remember { mutableStateOf(setOf<Long>()) }
    val items = vm.vaultItems
    Column(Modifier.fillMaxSize()) {
        ScreenHeader("Паролі", onBack = { vm.overlay = Overlay.None }) {
            TextButton(onClick = { addDialog = true }) { Text("＋ Додати") }
        }
        Row(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 6.dp), verticalAlignment = Alignment.CenterVertically) {
            Column(Modifier.weight(1f)) {
                Text("Пропонувати зберігати паролі")
                val note = if (vm.policy.allowPasswordSaving) "Зашифровано ключем Android Keystore; перегляд лише після підтвердження блокування екрана" else "Вимкнено політикою організації"
                Text(note, fontSize = 12.sp, color = MaterialTheme.colorScheme.onSurface.copy(alpha = 0.6f))
            }
            Switch(
                checked = s.offerSavePasswords && vm.policy.allowPasswordSaving, enabled = vm.policy.allowPasswordSaving,
                onCheckedChange = { v -> vm.updateSettings { it.copy(offerSavePasswords = v) } },
            )
        }
        HorizontalDivider()
        val report = remember(items) { vm.auditReport(items) }
        if (items.isNotEmpty()) {
            val text = if (report.issueCount == 0) "Аудит: проблем не знайдено"
            else "Аудит: повторних ${report.reused.sumOf { it.size }} · слабких ${report.weak.size} · старих ${report.old.size} · без пароля ${report.empty.size}"
            Text(text, Modifier.padding(horizontal = 16.dp, vertical = 6.dp), fontSize = 13.sp, color = if (report.issueCount == 0) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.error)
        }
        Row(Modifier.padding(horizontal = 8.dp)) {
            TextButton(onClick = { vm.beginExport() }, enabled = items.isNotEmpty()) { Text("Експорт (зашифр.)") }
            TextButton(onClick = { vm.beginImport() }) { Text("Імпорт") }
        }
        HorizontalDivider()
        val flagged = remember(report) {
            buildMap<Long, String> {
                report.reused.flatten().forEach { put(it.id, "повторюється") }
                report.weak.forEach { put(it.id, "слабкий") }
                report.old.forEach { putIfAbsent(it.id, "старий (понад рік)") }
            }
        }
        if (items.isEmpty()) {
            Box(Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) { Text("Збережених паролів немає") }
        } else LazyColumn(Modifier.weight(1f).fillMaxWidth()) {
            items(items, key = { it.id }) { c ->
                Column(Modifier.fillMaxWidth().padding(horizontal = 16.dp, vertical = 8.dp)) {
                    Text(c.host, style = MaterialTheme.typography.titleSmall)
                    Text(c.username.ifBlank { "(без імені)" }, fontSize = 14.sp)
                    flagged[c.id]?.let { Text("⚠ $it", fontSize = 12.sp, color = MaterialTheme.colorScheme.error) }
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(if (c.id in revealed) c.password else "••••••••••", Modifier.weight(1f), fontSize = 14.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        TextButton(onClick = { revealed = if (c.id in revealed) revealed - c.id else revealed + c.id }) { Text(if (c.id in revealed) "Сховати" else "Показати") }
                    }
                    Row {
                        TextButton(onClick = { vm.copySecret(c.username) }, enabled = c.username.isNotBlank()) { Text("Логін") }
                        TextButton(onClick = { vm.copySecret(c.password) }) { Text("Пароль") }
                        TextButton(onClick = { vm.deleteCredential(c.id) }) { Text("Видалити") }
                    }
                }
                HorizontalDivider()
            }
        }
        if (items.isNotEmpty()) TextButton(onClick = { confirmClear = true }, modifier = Modifier.padding(8.dp)) { Text("Видалити всі паролі") }
    }
    if (addDialog) AddCredentialDialog(vm) { addDialog = false }
    vm.vaultTransfer?.let { VaultTransferDialog(vm, it) }
    if (confirmClear) {
        AlertDialog(
            onDismissRequest = { confirmClear = false },
            title = { Text("Видалити всі паролі?") },
            text = { Text("Дію не можна скасувати.") },
            confirmButton = { TextButton(onClick = { vm.clearVault(); confirmClear = false }) { Text("Видалити") } },
            dismissButton = { TextButton(onClick = { confirmClear = false }) { Text("Скасувати") } },
        )
    }
}

@Composable
private fun AddCredentialDialog(vm: BrowserViewModel, close: () -> Unit) {
    val currentHost = vm.selected?.url?.let { com.dmmstudio.dmu.core.ParsedUrl.parse(it)?.host }.orEmpty()
    var host by remember { mutableStateOf(currentHost) }
    var user by remember { mutableStateOf("") }
    var pass by remember { mutableStateOf("") }
    var visible by remember { mutableStateOf(false) }
    AlertDialog(
        onDismissRequest = close,
        title = { Text("Новий пароль") },
        text = {
            Column {
                OutlinedTextField(host, { host = it }, singleLine = true, label = { Text("Сайт") })
                OutlinedTextField(user, { user = it }, singleLine = true, label = { Text("Логін") }, modifier = Modifier.padding(top = 6.dp))
                OutlinedTextField(
                    pass, { pass = it }, singleLine = true, label = { Text("Пароль") }, modifier = Modifier.padding(top = 6.dp),
                    visualTransformation = if (visible) androidx.compose.ui.text.input.VisualTransformation.None else PasswordVisualTransformation(),
                )
                Row {
                    TextButton(onClick = { pass = vm.generatePassword(); visible = true }) { Text("Згенерувати") }
                    TextButton(onClick = { visible = !visible }) { Text(if (visible) "Сховати" else "Показати") }
                }
            }
        },
        confirmButton = { TextButton(onClick = { if (vm.addCredential(host, user, pass)) close() }) { Text("Зберегти") } },
        dismissButton = { TextButton(onClick = close) { Text("Скасувати") } },
    )
}

// ---------- dialogs shown over the browser ----------

@Composable
fun FeatureDialogs(vm: BrowserViewModel) {
    vm.shot?.let { ShotDialog(vm, it) }
    if (vm.zoomDialog) ZoomDialog(vm)
    if (vm.clearDataDialog) ClearDataDialog(vm)
    vm.savePrompt?.let { prompt ->
        AlertDialog(
            onDismissRequest = { vm.dismissSavePassword() },
            title = { Text(if (prompt.update) "Оновити пароль?" else "Зберегти пароль?") },
            text = { Text(prompt.host + if (prompt.username.isNotEmpty()) "\nЛогін: ${prompt.username}" else "") },
            confirmButton = { TextButton(onClick = { vm.confirmSavePassword() }) { Text(if (prompt.update) "Оновити" else "Зберегти") } },
            dismissButton = { TextButton(onClick = { vm.dismissSavePassword() }) { Text("Не зараз") } },
        )
    }
    vm.fillChoices?.let { choices ->
        AlertDialog(
            onDismissRequest = { vm.fillChoices = null },
            title = { Text("Оберіть обліковий запис") },
            text = {
                Column {
                    choices.forEach { c ->
                        TextButton(onClick = { vm.selected?.let { tab -> vm.fillWith(tab, c) } }) { Text(c.username.ifBlank { "(без імені)" }) }
                    }
                }
            },
            confirmButton = { TextButton(onClick = { vm.fillChoices = null }) { Text("Закрити") } },
        )
    }
}

@Composable
private fun ShotDialog(vm: BrowserViewModel, result: ShotResult) {
    AlertDialog(
        onDismissRequest = { vm.shot = null },
        title = { Text("Знімок збережено") },
        text = { Text(result.label + if (result.uri != null) "\nПапка: Зображення/DMU" else "") },
        confirmButton = { TextButton(onClick = { vm.shot = null }) { Text("Закрити") } },
        dismissButton = {
            if (result.uri != null) TextButton(onClick = { vm.shareShot(result); vm.shot = null }) { Text("Поділитися") }
        },
    )
}

@Composable
private fun ZoomDialog(vm: BrowserViewModel) {
    val tab = vm.selected
    if (tab == null) { vm.zoomDialog = false; return }
    val current = if (tab.zoom > 0) tab.zoom else vm.settings.textZoom
    AlertDialog(
        onDismissRequest = { vm.zoomDialog = false },
        title = { Text("Масштаб сторінки: $current%") },
        text = {
            Column {
                Slider(value = current.toFloat(), onValueChange = { v -> vm.setTabZoom(tab, (v / 10).roundToInt() * 10) }, valueRange = 50f..300f)
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                    TextButton(onClick = { vm.setTabZoom(tab, current - 10) }) { Text("−") }
                    TextButton(onClick = { vm.setTabZoom(tab, 100) }) { Text("100%") }
                    TextButton(onClick = { vm.setTabZoom(tab, current + 10) }) { Text("+") }
                }
                Text("Також можна збільшувати щіпком двома пальцями.", fontSize = 12.sp)
            }
        },
        confirmButton = { TextButton(onClick = { vm.zoomDialog = false }) { Text("Готово") } },
        dismissButton = { TextButton(onClick = { vm.resetTabZoom(tab) }) { Text("За замовчуванням") } },
    )
}

private val clearRanges = listOf(
    "Остання година" to 3_600_000L,
    "Остання доба" to 86_400_000L,
    "Останній тиждень" to 604_800_000L,
    "Останні 4 тижні" to 2_419_200_000L,
    "Увесь час" to 0L,
)

@Composable
private fun ClearDataDialog(vm: BrowserViewModel) {
    var history by remember { mutableStateOf(true) }
    var cookies by remember { mutableStateOf(true) }
    var cache by remember { mutableStateOf(true) }
    var siteData by remember { mutableStateOf(true) }
    var permissions by remember { mutableStateOf(false) }
    var range by remember { mutableIntStateOf(clearRanges.lastIndex) }
    @Composable
    fun check(label: String, value: Boolean, change: (Boolean) -> Unit) {
        Row(Modifier.fillMaxWidth().clickable { change(!value) }, verticalAlignment = Alignment.CenterVertically) {
            Checkbox(checked = value, onCheckedChange = change)
            Text(label)
        }
    }
    AlertDialog(
        onDismissRequest = { vm.clearDataDialog = false },
        title = { Text("Очистити дані перегляду") },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState())) {
                check("Історія переглядів", history) { history = it }
                check("Cookie", cookies) { cookies = it }
                check("Кеш", cache) { cache = it }
                check("Дані сайтів", siteData) { siteData = it }
                check("Дозволи сайтів", permissions) { permissions = it }
                Text("Період для історії", Modifier.padding(top = 10.dp), style = MaterialTheme.typography.titleSmall)
                clearRanges.forEachIndexed { i, (label, _) ->
                    Row(Modifier.fillMaxWidth().clickable { range = i }, verticalAlignment = Alignment.CenterVertically) {
                        RadioButton(selected = range == i, onClick = { range = i })
                        Text(label, fontSize = 14.sp)
                    }
                }
                Text("Cookie, кеш і дані сайтів видаляються повністю: WebView не підтримує вибір періоду.", Modifier.padding(top = 8.dp), fontSize = 12.sp)
            }
        },
        confirmButton = {
            TextButton(
                onClick = { vm.clearBrowsingData(history, clearRanges[range].second, cookies, cache, siteData, permissions) },
                enabled = history || cookies || cache || siteData || permissions,
            ) { Text("Очистити") }
        },
        dismissButton = { TextButton(onClick = { vm.clearDataDialog = false }) { Text("Скасувати") } },
    )
}

@Composable
private fun VaultTransferDialog(vm: BrowserViewModel, transfer: BrowserViewModel.VaultTransfer) {
    var pass by remember(transfer) { mutableStateOf("") }
    var repeat by remember(transfer) { mutableStateOf("") }
    val export = transfer is BrowserViewModel.VaultTransfer.Export
    val valid = if (export) pass.length >= com.dmmstudio.dmu.core.VaultCrypto.MIN_PASSPHRASE && pass == repeat else pass.isNotEmpty()
    AlertDialog(
        onDismissRequest = { vm.vaultTransfer = null },
        title = { Text(if (export) "Експорт паролів" else "Імпорт паролів") },
        text = {
            Column {
                if (export) Text("Файл шифрується AES-256-GCM; ключ виводиться з парольної фрази (PBKDF2). Без фрази файл не відновити. Мінімум ${com.dmmstudio.dmu.core.VaultCrypto.MIN_PASSPHRASE} символів.", fontSize = 12.sp)
                OutlinedTextField(pass, { pass = it }, singleLine = true, label = { Text("Парольна фраза") }, visualTransformation = PasswordVisualTransformation(), modifier = Modifier.padding(top = 8.dp))
                if (export) OutlinedTextField(repeat, { repeat = it }, singleLine = true, label = { Text("Повторіть фразу") }, visualTransformation = PasswordVisualTransformation(), modifier = Modifier.padding(top = 6.dp))
            }
        },
        confirmButton = {
            TextButton(enabled = valid, onClick = {
                if (transfer is BrowserViewModel.VaultTransfer.Import) vm.importVault(transfer.text, pass) else vm.exportVault(pass)
            }) { Text(if (export) "Експортувати" else "Імпортувати") }
        },
        dismissButton = { TextButton(onClick = { vm.vaultTransfer = null }) { Text("Скасувати") } },
    )
}
