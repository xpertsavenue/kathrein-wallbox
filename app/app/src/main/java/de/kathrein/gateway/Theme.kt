package de.kathrein.gateway

import android.os.Build
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.*
import androidx.compose.runtime.Composable
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext

/** Die üblichen Material-Design-Farben (500er-Töne), aus denen die Akzentfarbe gewählt wird. */
val AccentColors: List<Pair<String, Color>> = listOf(
    "Rot" to Color(0xFFF44336), "Pink" to Color(0xFFE91E63), "Lila" to Color(0xFF9C27B0), "Tiefviolett" to Color(0xFF673AB7),
    "Indigo" to Color(0xFF3F51B5), "Blau" to Color(0xFF2196F3), "Hellblau" to Color(0xFF03A9F4), "Cyan" to Color(0xFF00BCD4),
    "Türkis" to Color(0xFF009688), "Grün" to Color(0xFF4CAF50), "Hellgrün" to Color(0xFF8BC34A), "Limette" to Color(0xFFCDDC39),
    "Gelb" to Color(0xFFFFEB3B), "Bernstein" to Color(0xFFFFC107), "Orange" to Color(0xFFFF9800), "Tieforange" to Color(0xFFFF5722),
    "Braun" to Color(0xFF795548), "Blaugrau" to Color(0xFF607D8B),
)

private fun hsl(h: Float, s: Float, l: Float): Color {
    val c = (1f - kotlin.math.abs(2f * l - 1f)) * s
    val hp = ((h % 360f) + 360f) % 360f / 60f
    val x = c * (1f - kotlin.math.abs(hp % 2f - 1f))
    val (r, g, b) = when {
        hp < 1 -> Triple(c, x, 0f); hp < 2 -> Triple(x, c, 0f); hp < 3 -> Triple(0f, c, x)
        hp < 4 -> Triple(0f, x, c); hp < 5 -> Triple(x, 0f, c); else -> Triple(c, 0f, x)
    }
    val m = l - c / 2f
    return Color((r + m).coerceIn(0f, 1f), (g + m).coerceIn(0f, 1f), (b + m).coerceIn(0f, 1f))
}

/** Farbschema aus einer Akzentfarbe: Tonwerte nach Art von Material 3 (hell/dunkel), optional reines Schwarz. */
fun schemeFromSeed(seed: Color, dark: Boolean, amoled: Boolean): ColorScheme {
    val hsv = FloatArray(3)
    android.graphics.Color.colorToHSV(android.graphics.Color.argb(255, (seed.red * 255).toInt(), (seed.green * 255).toInt(), (seed.blue * 255).toInt()), hsv)
    val h = hsv[0]
    val s = hsv[1].coerceIn(0.15f, 0.9f)
    val sn = (s * 0.18f).coerceAtLeast(0.04f)   // neutrale Flächen mit leichtem Farbstich
    val sv = (s * 0.22f).coerceAtLeast(0.05f)
    return if (!dark) lightColorScheme(
        primary = hsl(h, s, 0.38f), onPrimary = Color.White,
        primaryContainer = hsl(h, s.coerceAtMost(0.85f), 0.87f), onPrimaryContainer = hsl(h, s, 0.10f),
        secondary = hsl(h, s * 0.35f, 0.40f), onSecondary = Color.White,
        secondaryContainer = hsl(h, s * 0.45f, 0.88f), onSecondaryContainer = hsl(h, s * 0.45f, 0.12f),
        tertiary = hsl(h + 60f, s * 0.45f, 0.40f), onTertiary = Color.White,
        tertiaryContainer = hsl(h + 60f, s * 0.5f, 0.88f), onTertiaryContainer = hsl(h + 60f, s * 0.5f, 0.12f),
        background = hsl(h, sn, 0.98f), onBackground = hsl(h, sn, 0.10f),
        surface = hsl(h, sn, 0.98f), onSurface = hsl(h, sn, 0.10f),
        surfaceVariant = hsl(h, sv, 0.90f), onSurfaceVariant = hsl(h, sv, 0.30f),
        outline = hsl(h, sv, 0.46f), outlineVariant = hsl(h, sv, 0.80f),
        surfaceContainerLowest = Color.White, surfaceContainerLow = hsl(h, sn, 0.96f), surfaceContainer = hsl(h, sn, 0.94f),
        surfaceContainerHigh = hsl(h, sn, 0.92f), surfaceContainerHighest = hsl(h, sn, 0.90f),
        error = Color(0xFFB3261E),
    ) else {
        val base = if (amoled) 0f else 0.08f
        darkColorScheme(
            primary = hsl(h, s.coerceAtMost(0.8f), 0.78f), onPrimary = hsl(h, s, 0.14f),
            primaryContainer = hsl(h, s * 0.8f, 0.25f), onPrimaryContainer = hsl(h, s, 0.88f),
            secondary = hsl(h, s * 0.35f, 0.78f), onSecondary = hsl(h, s * 0.35f, 0.15f),
            secondaryContainer = hsl(h, s * 0.35f, 0.25f), onSecondaryContainer = hsl(h, s * 0.45f, 0.88f),
            tertiary = hsl(h + 60f, s * 0.45f, 0.78f), onTertiary = hsl(h + 60f, s * 0.45f, 0.15f),
            tertiaryContainer = hsl(h + 60f, s * 0.4f, 0.25f), onTertiaryContainer = hsl(h + 60f, s * 0.5f, 0.88f),
            background = hsl(h, sn, base), onBackground = hsl(h, sn, 0.90f),
            surface = hsl(h, sn, base), onSurface = hsl(h, sn, 0.90f),
            surfaceVariant = hsl(h, sv, 0.25f), onSurfaceVariant = hsl(h, sv, 0.80f),
            outline = hsl(h, sv, 0.60f), outlineVariant = hsl(h, sv, 0.28f),
            surfaceContainerLowest = hsl(h, sn, if (amoled) 0f else 0.05f), surfaceContainerLow = hsl(h, sn, if (amoled) 0.05f else 0.10f),
            surfaceContainer = hsl(h, sn, if (amoled) 0.08f else 0.12f), surfaceContainerHigh = hsl(h, sn, if (amoled) 0.12f else 0.16f),
            surfaceContainerHighest = hsl(h, sn, if (amoled) 0.16f else 0.20f),
            error = Color(0xFFF2B8B5),
        )
    }
}

fun isDark(prefs: Prefs, system: Boolean) = when (prefs.themeMode) { 1 -> false; 2 -> true; else -> system }

/** Material You (dynamische Farben ab Android 12) oder gewählte Akzentfarbe; Hell/Dunkel nach System oder Wahl. */
@Composable
fun AppTheme(prefs: Prefs, content: @Composable () -> Unit) {
    val dark = isDark(prefs, isSystemInDarkTheme())
    val ctx = LocalContext.current
    var scheme = if (prefs.dynamicColor && Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        if (dark) dynamicDarkColorScheme(ctx) else dynamicLightColorScheme(ctx)
    } else schemeFromSeed(AccentColors[prefs.accent.coerceIn(0, AccentColors.lastIndex)].second, dark, prefs.amoled)
    if (dark && prefs.amoled && prefs.dynamicColor) scheme = scheme.copy(
        background = Color.Black, surface = Color.Black, surfaceContainerLowest = Color.Black,
        surfaceContainerLow = Color(0xFF0D0D0D), surfaceContainer = Color(0xFF141414),
        surfaceContainerHigh = Color(0xFF1C1C1C), surfaceContainerHighest = Color(0xFF242424),
    )
    MaterialTheme(colorScheme = scheme, content = content)
}
