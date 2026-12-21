package dev.onlooker.app.ui.theme

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Outline
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.pow
import kotlin.math.sign
import kotlin.math.sin

// Everything that floats over the picture is glass (apps/ios/DESIGN.md).
// This is not a blur: Android cannot blur what is behind a view that sits
// over the camera's surface. It is a see-through fill with a thin light
// edge. The three alpha values are chosen by eye.

/** The dark layer of the glass, in the background colour: keeps white text readable over a bright picture. */
const val GLASS_SHADE_ALPHA = 0.46f

/** The light wash over the dark layer. On the dark screens it is what makes a card show. */
const val GLASS_WASH_ALPHA = 0.10f

/** The thin light edge. */
const val GLASS_EDGE_ALPHA = 0.20f

object GlassShapes {
    val card: Shape = RoundedCornerShape(Metrics.cardRadius)
    val capsule: Shape = CircleShape
    val circle: Shape = CircleShape
    val banner: Shape = RoundedCornerShape(22.dp)
}

/** A glass surface in `shape`. */
fun Modifier.glass(shape: Shape): Modifier = this
    .clip(shape)
    .background(Palette.background.copy(alpha = GLASS_SHADE_ALPHA))
    .background(Color.White.copy(alpha = GLASS_WASH_ALPHA))
    .border(1.dp, Color.White.copy(alpha = GLASS_EDGE_ALPHA), shape)

/** A glass card. */
fun Modifier.glassCard(shape: Shape = GlassShapes.card): Modifier = glass(shape)

/** A glass capsule, for chips and pills over the picture. */
fun Modifier.glassChip(): Modifier = glass(GlassShapes.capsule)

/** The outline |x|^5 + |y|^5 = 1 fitted to `size`: the icon tile's curve. */
fun superellipsePath(size: Size, exponent: Double = 5.0, steps: Int = 96): Path {
    val rx = size.width / 2
    val ry = size.height / 2
    val power = 2 / exponent
    val path = Path()
    for (i in 0 until steps) {
        val a = i.toDouble() / steps * 2 * PI
        val c = cos(a)
        val s = sin(a)
        val x = rx + rx * (sign(c) * abs(c).pow(power)).toFloat()
        val y = ry + ry * (sign(s) * abs(s).pow(power)).toFloat()
        if (i == 0) path.moveTo(x, y) else path.lineTo(x, y)
    }
    path.close()
    return path
}

/** The icon tile's shape (apps/ios/DESIGN.md, "One icon"). */
object Superellipse : Shape {
    override fun createOutline(size: Size, layoutDirection: LayoutDirection, density: Density): Outline =
        Outline.Generic(superellipsePath(size))
}
