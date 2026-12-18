package dev.onlooker.app.ui.theme

import android.provider.Settings
import androidx.compose.animation.core.EaseOut
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.interaction.collectIsPressedAsState
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.defaultMinSize
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp

/** How much of a button shows while it is pressed. */
private const val PRESSED_ALPHA = 0.8f

/** A click with the app's press look: the content dims while pressed, with no ripple. */
@Composable
fun Modifier.press(
    enabled: Boolean = true, role: Role? = Role.Button, onClickLabel: String? = null, onClick: () -> Unit,
): Modifier {
    val source = remember { MutableInteractionSource() }
    val pressed by source.collectIsPressedAsState()
    return this.alpha(if (pressed) PRESSED_ALPHA else 1f).clickable(
        interactionSource = source, indication = null, enabled = enabled,
        onClickLabel = onClickLabel, role = role, onClick = onClick,
    )
}

/** White: the one main action on a screen. */
@Composable
fun PrimaryButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, enabled: Boolean = true) {
    val shape = RoundedCornerShape(Metrics.buttonRadius)
    Box(
        modifier.fillMaxWidth().defaultMinSize(minHeight = Metrics.buttonHeight).clip(shape)
            .background(if (enabled) Color.White else Color.White.copy(alpha = 0.14f))
            .press(enabled = enabled, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, style = Type.button, color = if (enabled) Palette.background else Palette.ink.copy(alpha = 0.55f))
    }
}

/** Glass: everything else. */
@Composable
fun SecondaryButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    Box(
        modifier.fillMaxWidth().defaultMinSize(minHeight = Metrics.buttonHeight - 2.dp)
            .glass(RoundedCornerShape(Metrics.buttonRadius - 2.dp)).press(onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, style = Type.button, color = Palette.ink)
    }
}

/** A small white capsule, as the permission cards' Allow. */
@Composable
fun CapsuleButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    Box(
        modifier.defaultMinSize(minHeight = 34.dp).clip(CircleShape).background(Color.White)
            .press(onClick = onClick).padding(horizontal = 16.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, style = outfit(14, FontWeight.SemiBold), color = Palette.background)
    }
}

/** A glass capsule with a word, for a screen's one way out over the picture. */
@Composable
fun GlassTextButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    Box(
        modifier.height(Metrics.chipHeight).glassChip().press(onClick = onClick).padding(horizontal = 18.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, style = Type.label, color = Palette.ink)
    }
}

/** A round glass button with a glyph, as Settings on the camera bar. `label` is what a screen reader says. */
@Composable
fun GlassCircleButton(glyph: Glyph, label: String, onClick: () -> Unit, modifier: Modifier = Modifier, size: Dp = 44.dp) {
    Box(
        modifier.size(size).glass(GlassShapes.circle).press(onClick = onClick).semantics { contentDescription = label },
        contentAlignment = Alignment.Center,
    ) {
        GlyphIcon(glyph, size = size * 0.42f)
    }
}

/** A word that is a button, as Done at the top of a sheet. */
@Composable
fun TextAction(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, colour: Color = Palette.brand) {
    Box(
        modifier.defaultMinSize(minWidth = 48.dp, minHeight = 48.dp).press(onClick = onClick).padding(horizontal = 4.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, style = Type.label, color = colour)
    }
}

/** A status dot; status colours glow a little. */
@Composable
fun StatusDot(colour: Color, modifier: Modifier = Modifier, size: Dp = 8.dp) {
    Box(
        modifier.size(size).drawBehind {
            val glow = this.size.minDimension / 2 + 4.dp.toPx()
            drawCircle(Brush.radialGradient(listOf(colour.copy(alpha = 0.7f), Color.Transparent), radius = glow), glow)
            drawCircle(colour)
        },
    )
}

/**
 * A dot with a ring that spreads out from it while something is awaited:
 * from the dot's size to 2.6 times it, fading from 60% to nothing, every
 * 1.6 seconds. Still when the system's animations are turned off.
 */
@Composable
fun PulsingDot(colour: Color, pulses: Boolean, modifier: Modifier = Modifier) {
    val resolver = LocalContext.current.contentResolver
    val animationsOn = remember(resolver) {
        Settings.Global.getFloat(resolver, Settings.Global.ANIMATOR_DURATION_SCALE, 1f) > 0f
    }
    Box(modifier.size(10.dp), contentAlignment = Alignment.Center) {
        if (pulses && animationsOn) {
            val spread by rememberInfiniteTransition(label = "pulse").animateFloat(
                initialValue = 0f, targetValue = 1f,
                animationSpec = infiniteRepeatable(tween(1600, easing = EaseOut), RepeatMode.Restart),
                label = "spread",
            )
            Box(
                Modifier.fillMaxSize().graphicsLayer {
                    val scale = 1f + 1.6f * spread
                    scaleX = scale
                    scaleY = scale
                    alpha = 0.6f * (1f - spread)
                }.background(colour, CircleShape),
            )
        }
        Box(Modifier.fillMaxSize().background(colour, CircleShape))
    }
}

/** The soft violet light behind the first screens, up and to the right of the centre. Fills what it is put in. */
@Composable
fun BrandGlow(modifier: Modifier = Modifier) {
    Box(
        modifier.fillMaxSize().clearAndSetSemantics {}.drawBehind {
            val centre = Offset(size.width / 2 + 80.dp.toPx(), size.height / 2 - 220.dp.toPx())
            val radius = 300.dp.toPx()
            drawCircle(
                Brush.radialGradient(
                    0f to Palette.brand.copy(alpha = 0.30f), 0.45f to Palette.brand.copy(alpha = 0.16f), 1f to Color.Transparent,
                    center = centre, radius = radius,
                ),
                radius, centre,
            )
        },
    )
}
