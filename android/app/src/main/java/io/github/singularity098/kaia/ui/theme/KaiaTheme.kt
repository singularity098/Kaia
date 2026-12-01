package io.github.singularity098.kaia.ui.theme

import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.sp
import io.github.singularity098.kaia.R

/** The desktop's themes (LookAndFeel.cpp `themes()`): same names (stored in settings), same colours. */
@Immutable
data class ThemeDef(
    val name: String,
    val background: Long, val tint: Long,
    val text: Long, val textDim: Long,
    val inkA: Long, val inkB: Long, val inkC: Long,
    val glowA: Long, val glowB: Long,
    val dominant: Long,
    val mono: Boolean = false, val scanlines: Boolean = false, val neon: Boolean = false,
)

val themeDefs = listOf(
    ThemeDef("Default",    0xff0a0b0d, 0,          0xffe6e7ea, 0xff858a94, 0xff3d8bff, 0xff3d8bff, 0xff3d8bff, 0,          0,          0xff3d8bff),
    ThemeDef("Iris",       0xff09080c, 0xffffffff, 0xffe6e2ee, 0xff8e889c, 0xffd59ae0, 0xffa85eea, 0xff7d84ff, 0x12a85eea, 0x0d7278fe, 0xffa85eea),
    ThemeDef("Ember",      0xff0c0807, 0xffffdcc8, 0xfff0e2d8, 0xff9c8a80, 0xffffb36b, 0xffff6a3d, 0xffe0336f, 0x14ff6e28, 0x0dc8285a, 0xffff6a3d),
    ThemeDef("Abyss",      0xff05090d, 0xffa0e6ff, 0xffd8eaf0, 0xff7f99a5, 0xff7ff5e0, 0xff2ec8e8, 0xff3a7bff, 0x1200c8dc, 0x0f285aff, 0xff2ec8e8),
    ThemeDef("Phosphor",   0xff030603, 0xff5aff8c, 0xff9cf0b0, 0xff5f9c6c, 0xffb8ffc8, 0xff4dff88, 0xff22d36a, 0x123cff78, 0,          0xff4dff88, mono = true, scanlines = true),
    ThemeDef("Synthwave",  0xff0a0614, 0xffff78dc, 0xffece2fa, 0xff9486ab, 0xffff4fd8, 0xffb65cff, 0xff29e0ff, 0x1cff3caa, 0x1400dcff, 0xffb65cff, neon = true),
    ThemeDef("Gold Leaf",  0xff0a0907, 0xffffe6b4, 0xffece4d4, 0xff948a76, 0xfff6e2b3, 0xffd4af6a, 0xffa77c3c, 0x0fe6be6e, 0,          0xffd4af6a),
    ThemeDef("Aurora",     0xff050a09, 0xffaaffdc, 0xffdcefe8, 0xff82988f, 0xff8dffc3, 0xff2fd6c3, 0xff9a6bff, 0x123cffaa, 0x14965aff, 0xff2fd6c3),
    ThemeDef("Blood Moon", 0xff0b0506, 0xffffaab4, 0xffeedcde, 0xff9b8285, 0xffff9aa4, 0xffe0263f, 0xffa3123a, 0x1ac81428, 0x0f780028, 0xffe0263f),
    ThemeDef("Glacier",    0xff0a0d11, 0xffc8e1ff, 0xffe6eef7, 0xff8796a8, 0xffffffff, 0xffcfe6ff, 0xff8fbaf0, 0x0faad2ff, 0x08ffffff, 0xff8fbaf0),
    ThemeDef("Graphite",   0xff0b0b0b, 0xffffffff, 0xffe8e8e8, 0xff8e8e8e, 0xffffffff, 0xffd0d0d0, 0xff8e8e8e, 0x08ffffff, 0,          0xffa0a0a0),
    ThemeDef("Oxide",      0xff0b0908, 0xffffd2b4, 0xffeee2d8, 0xff978a80, 0xfff0a46c, 0xffc8693c, 0xff4fc2a6, 0x14d27846, 0x0f3cbea0, 0xffc8693c),
)

/** The colour tokens of the desktop's `Colours::` namespace, for one theme. */
@Immutable
class KaiaColors(val index: Int, val tintPads: Boolean) {
    val def = themeDefs[index.coerceIn(0, themeDefs.size - 1)]
    val gradient = index != 0
    val background = Color(def.background)
    val text = Color(def.text)
    val textDim = Color(def.textDim)
    val inkA = Color(def.inkA)
    val inkB = Color(def.inkB)
    val inkC = Color(def.inkC)
    val glowA = Color(def.glowA)
    val glowB = Color(def.glowB)
    val dominant = Color(def.dominant)
    val good = Color(0xff58c49a)
    val warning = Color(0xffe8b04a)
    val error = Color(0xffe8625a)

    private val tintColor = Color(def.tint)
    val panel: Color = if (gradient) lerp(background, tintColor, 0.03f) else Color(0xff111316)
    val panelRaised: Color = if (gradient) lerp(background, tintColor, 0.07f) else Color(0xff1a1d21)
    val outline: Color = if (gradient) lerp(background, tintColor, 0.12f) else Color(0xff272a30)
    val padEmpty: Color = if (gradient) tintColor.copy(alpha = 0.018f) else Color(0xff131518)
    val padLoaded: Color = if (gradient) tintColor.copy(alpha = 0.038f) else Color(0xff1c1f24)
    val accent: Color = inkB
    val accentDim: Color = if (gradient) darker(inkB, 0.45f) else Color(0xff1f4580)

    /** A colour along the highlight gradient (0..1), like `inkAt()`. */
    fun inkAt(position: Float): Color {
        val p = position.coerceIn(0f, 1f)
        return if (p < 0.55f) lerp(inkA, inkB, p / 0.55f) else lerp(inkB, inkC, (p - 0.55f) / 0.45f)
    }

    /** The highlight brush across [width] x [height] (slightly tilted), or the plain accent. */
    fun ink(width: Float, height: Float, alpha: Float = 1f): Brush =
        if (!gradient) Brush.linearGradient(listOf(accent.copy(alpha = alpha), accent.copy(alpha = alpha)))
        else Brush.linearGradient(
            0f to inkA.copy(alpha = alpha), 0.55f to inkB.copy(alpha = alpha), 1f to inkC.copy(alpha = alpha),
            start = Offset.Zero, end = Offset(width.coerceAtLeast(1f), height * 0.35f),
        )

    val inkHorizontal: Brush
        get() = if (!gradient) Brush.horizontalGradient(listOf(accent, accent))
                else Brush.horizontalGradient(0f to inkA, 0.55f to inkB, 1f to inkC)

    companion object {
        private fun darker(c: Color, factor: Float) = Color(c.red * factor, c.green * factor, c.blue * factor, c.alpha)
    }
}

val Jost = FontFamily(
    Font(R.font.jost_light, FontWeight.Light),
    Font(R.font.jost_regular, FontWeight.Normal),
    Font(R.font.jost_bold, FontWeight.Bold),
)
val PlexMono = FontFamily(
    Font(R.font.ibmplexmono_light, FontWeight.Light),
    Font(R.font.ibmplexmono_regular, FontWeight.Normal),
    Font(R.font.ibmplexmono_semibold, FontWeight.Bold),
)

@Immutable
class KaiaType(mono: Boolean) {
    val family = if (mono) PlexMono else Jost
    private val scale = if (mono) 0.92f else 1f      // Plex Mono runs wider than Jost
    fun style(size: Float, bold: Boolean = false, weight: FontWeight? = null): TextStyle =
        TextStyle(fontFamily = family, fontSize = (size * scale).sp,
                  fontWeight = weight ?: if (bold) FontWeight.Bold else FontWeight.Normal)
    val body = style(14f)
    val small = style(12f)
    val tiny = style(10.5f)
    val label = style(13f, bold = true)
    val title = style(18f, bold = true)
    val big = style(24f, weight = FontWeight.Light)
    fun size(s: TextUnit) = TextStyle(fontFamily = family, fontSize = s)
}

val LocalKaiaColors = staticCompositionLocalOf { KaiaColors(0, false) }
val LocalKaiaType = staticCompositionLocalOf { KaiaType(false) }

object Kaia {
    val colors: KaiaColors @Composable get() = LocalKaiaColors.current
    val type: KaiaType @Composable get() = LocalKaiaType.current
}

@Composable
fun KaiaTheme(themeIndex: Int, tintPads: Boolean, content: @Composable () -> Unit) {
    val colors = KaiaColors(themeIndex, tintPads)
    CompositionLocalProvider(
        LocalKaiaColors provides colors,
        LocalKaiaType provides KaiaType(colors.def.mono),
        content = content,
    )
}
