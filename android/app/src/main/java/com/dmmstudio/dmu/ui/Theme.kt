package com.dmmstudio.dmu.ui

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import com.dmmstudio.dmu.core.Settings

fun parseAccent(hex: String): Color =
    runCatching { Color(android.graphics.Color.parseColor(hex)) }.getOrDefault(Color(0xFF2F6DF6))

@Composable
fun isDarkTheme(settings: Settings): Boolean = when (settings.themeMode) {
    "dark" -> true
    "light" -> false
    else -> isSystemInDarkTheme()
}

@Composable
fun DmuTheme(settings: Settings, content: @Composable () -> Unit) {
    val accent = parseAccent(settings.accentColor)
    val scheme = if (isDarkTheme(settings)) {
        darkColorScheme(
            primary = accent, background = Color(0xFF16181C), surface = Color(0xFF1E2127),
            surfaceVariant = Color(0xFF2A2E36), onBackground = Color(0xFFE1E3E6), onSurface = Color(0xFFE1E3E6),
        )
    } else {
        lightColorScheme(
            primary = accent, background = Color.White, surface = Color(0xFFF6F7F9),
            surfaceVariant = Color(0xFFE9ECF1), onBackground = Color(0xFF1B1D21), onSurface = Color(0xFF1B1D21),
        )
    }
    MaterialTheme(colorScheme = scheme, content = content)
}
