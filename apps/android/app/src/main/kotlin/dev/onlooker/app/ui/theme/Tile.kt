package dev.onlooker.app.ui.theme

import android.graphics.BlurMaskFilter
import androidx.annotation.DrawableRes
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ColorFilter
import androidx.compose.ui.graphics.Paint
import androidx.compose.ui.graphics.drawscope.drawIntoCanvas
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import dev.onlooker.app.R

/** The app's one family of line glyphs: 24 grid, round ends. They take the colour given where they are drawn. */
enum class Glyph(@DrawableRes val drawable: Int) {
    HEADSET(R.drawable.ic_glyph_headset),
    CAMERA(R.drawable.ic_glyph_camera),
    NETWORK(R.drawable.ic_glyph_network),
    SHIELD(R.drawable.ic_glyph_shield),
    PHOTOS(R.drawable.ic_glyph_photos),
    SCREEN(R.drawable.ic_glyph_screen),
    VIDEO(R.drawable.ic_glyph_video),
    PHONE(R.drawable.ic_glyph_phone),
    QR(R.drawable.ic_glyph_qr),
    SLIDERS(R.drawable.ic_glyph_sliders),
    MICROPHONE(R.drawable.ic_glyph_microphone),
    SOUND(R.drawable.ic_glyph_sound),
    CLOSE(R.drawable.ic_glyph_close),
    BACK(R.drawable.ic_glyph_back),
    DOWN(R.drawable.ic_glyph_down),
    RIGHT(R.drawable.ic_glyph_right),
    CHECK(R.drawable.ic_glyph_check),
    ALERT(R.drawable.ic_glyph_alert),
}

/** The glyph at `size`, in `tint`. Decoration: screen readers skip it. */
@Composable
fun GlyphIcon(glyph: Glyph, modifier: Modifier = Modifier, size: Dp = 20.dp, tint: Color = Palette.ink) {
    Image(painterResource(glyph.drawable), contentDescription = null, modifier.size(size), colorFilter = ColorFilter.tint(tint))
}

/** What a tile is, said by its colour. */
enum class TileTone {
    /** What a screen is about: the headset, the camera. */
    BRAND,

    /** List rows and extras. */
    GLASS,

    /** "The phone lost its place", only. */
    WARN,
}

private val brandFill = Brush.linearGradient(listOf(Color(0xFFB5A8FF), Color(0xFF7D6BFF), Color(0xFF4F3BD6)))
private val warnFill = Brush.linearGradient(listOf(Color(0xFFFFD17A), Color(0xFFFFA626), Color(0xFFE07800)))
private val glassFill = Brush.linearGradient(listOf(Color.White.copy(alpha = 0.16f), Color.White.copy(alpha = 0.10f)))
private val highlight = Brush.verticalGradient(0f to Color.White.copy(alpha = 0.26f), 0.5f to Color.Transparent)
private val brandShadow = Color(0xFF3D29AB).copy(alpha = 0.45f)
private val warnShadow = Color(0xFFAB5900).copy(alpha = 0.40f)

/**
 * The one icon (apps/ios/DESIGN.md): a superellipse tile with a top
 * highlight and a soft shadow, and a white glyph on it at half its size.
 * The glass tile has no shadow: it is see-through, and a shadow would show
 * through it.
 */
@Composable
fun Tile(glyph: Glyph, modifier: Modifier = Modifier, tone: TileTone = TileTone.BRAND, size: Dp = 48.dp) {
    val shadow = when (tone) {
        TileTone.BRAND -> brandShadow
        TileTone.WARN -> warnShadow
        TileTone.GLASS -> null
    }
    Box(
        modifier.size(size).drawWithCache {
            val blur = this.size.width * 0.12f
            if (shadow == null || blur <= 0f) return@drawWithCache onDrawBehind {}
            val path = superellipsePath(this.size)
            val paint = Paint().apply { color = shadow }
            // Blurred by 12% of the tile's size and moved down by 8%.
            paint.asFrameworkPaint().maskFilter = BlurMaskFilter(blur, BlurMaskFilter.Blur.NORMAL)
            onDrawBehind {
                translate(top = this.size.height * 0.08f) {
                    drawIntoCanvas { it.drawPath(path, paint) }
                }
            }
        },
        contentAlignment = Alignment.Center,
    ) {
        val fill = when (tone) {
            TileTone.BRAND -> brandFill
            TileTone.WARN -> warnFill
            TileTone.GLASS -> glassFill
        }
        Box(
            Modifier.matchParentSize().clip(Superellipse).background(fill).background(highlight)
                .border(1.dp, Color.White.copy(alpha = 0.22f), Superellipse),
        )
        // The glyph's own small shadow, then the glyph.
        GlyphIcon(glyph, Modifier.offset(y = 1.dp), size * 0.5f, Color.Black.copy(alpha = 0.35f))
        GlyphIcon(glyph, size = size * 0.5f, tint = Color.White)
    }
}
