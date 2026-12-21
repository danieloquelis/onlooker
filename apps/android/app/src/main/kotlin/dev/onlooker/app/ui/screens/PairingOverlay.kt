package dev.onlooker.app.ui.screens

import android.graphics.Bitmap
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInWindow
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import dev.onlooker.app.pairing.PairingSession
import dev.onlooker.app.pairing.QrMatrix
import dev.onlooker.app.ui.PairingState
import dev.onlooker.app.ui.StatusTone
import dev.onlooker.app.ui.theme.GlassCircleButton
import dev.onlooker.app.ui.theme.GlassTextButton
import dev.onlooker.app.ui.theme.Glyph
import dev.onlooker.app.ui.theme.GlyphIcon
import dev.onlooker.app.ui.theme.Metrics
import dev.onlooker.app.ui.theme.OnlookerTheme
import dev.onlooker.app.ui.theme.Palette
import dev.onlooker.app.ui.theme.PulsingDot
import dev.onlooker.app.ui.theme.Type
import dev.onlooker.app.ui.theme.glassChip
import dev.onlooker.app.ui.theme.outfit
import kotlin.math.roundToInt

/** The white around the code, as a share of its width: a little over the four modules a reader wants. */
private const val QUIET_SHARE = 0.12f

/**
 * How dark the camera's picture is behind the code. The picture is a view
 * of its own behind this one and cannot be blurred from here, so it is
 * dimmed: dark enough for the words to read.
 */
private const val PAIRING_DIM_ALPHA = 0.6f

/** Between the status chip and the bottom row. */
private val statusGap = 18.dp

/**
 * The pairing screen, drawn over the live camera: the code at its stated
 * size at the exact centre of the display, a chip that says where things
 * stand, and the library and settings at their places on the camera bar.
 *
 * It must fill the window, with no padding around it: the code's place is
 * measured from the window's centre. `placed` is told where the code is,
 * in the window's pixels: left, top, width.
 */
@Composable
fun PairingOverlay(
    state: PairingState,
    lastItem: Bitmap?,
    onDone: () -> Unit,
    onLibrary: () -> Unit,
    onSettings: () -> Unit,
    modifier: Modifier = Modifier,
    placed: (Float, Float, Int) -> Unit = { _, _, _ -> },
) {
    OnlookerTheme {
        Box(modifier.fillMaxSize().background(Color.Black.copy(alpha = PAIRING_DIM_ALPHA))) {
            PairingCode(state.codeText, state.displayWidthMm, Modifier.align(Alignment.Center), placed)

            Box(Modifier.fillMaxSize().windowInsetsPadding(WindowInsets.safeDrawing)) {
                Column(
                    Modifier.fillMaxSize()
                        .padding(start = Metrics.screenPadding, end = Metrics.screenPadding, top = Metrics.screenPadding),
                    horizontalAlignment = Alignment.CenterHorizontally,
                ) {
                    Box(Modifier.fillMaxWidth().height(Metrics.chipHeight)) {
                        if (state.showDone) GlassTextButton("Done", onDone, Modifier.align(Alignment.CenterEnd))
                    }
                    Text(
                        "Look at this code with the headset", Modifier.padding(top = 4.dp).semantics { heading() },
                        style = Type.sectionTitle, color = Palette.ink, textAlign = TextAlign.Center,
                    )
                    Text(
                        "Hold the phone still, screen facing the headset.", Modifier.padding(top = 8.dp),
                        style = Type.detail, color = Palette.ink2, textAlign = TextAlign.Center,
                    )
                    Spacer(Modifier.weight(1f))
                    StatusChip(state)
                    Spacer(Modifier.height(Metrics.barBottomInset + Metrics.shutterSize + statusGap))
                }

                // The hint takes the shutter's place, between the corners.
                Row(
                    Modifier.align(Alignment.BottomCenter).fillMaxWidth()
                        .padding(start = Metrics.barSideInset, end = Metrics.barSideInset, bottom = Metrics.barBottomInset)
                        .height(Metrics.shutterSize),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    LastItemButton(lastItem, onLibrary)
                    // Broken by hand: two even lines fit between the corners.
                    Text(
                        if (state.cameraCantSee) "Uncover the back camera,\nor add light" else "Phone and headset\non the same Wi-Fi",
                        Modifier.weight(1f).padding(horizontal = 12.dp),
                        style = Type.detail, color = Palette.ink2, textAlign = TextAlign.Center,
                    )
                    GlassCircleButton(Glyph.SLIDERS, "Settings", onSettings, size = Metrics.barButtonSize)
                }
            }
        }
    }
}

/**
 * The code on its white card. The code is `PairingSession.QR_MM` wide on
 * the glass: the window covers the display, so its pixels across are the
 * display's, and `displayWidthMm` turns millimetres into pixels. The pixels
 * are square, so the same number serves down the screen.
 */
@Composable
private fun PairingCode(text: String?, displayWidthMm: Double, modifier: Modifier, placed: (Float, Float, Int) -> Unit) {
    val pixelsAcross = LocalWindowInfo.current.containerSize.width
    val widthPixels = (PairingSession.QR_MM * pixelsAcross / displayWidthMm).roundToInt()
    val width = with(LocalDensity.current) { widthPixels.toDp() }
    val matrix = remember(text) { text?.let(QrMatrix::of) }
    val card = RoundedCornerShape(44.dp)

    Box(
        // The shadow is on the card alone, not on the code's modules.
        modifier.size(width * (1 + 2 * QUIET_SHARE)).shadow(30.dp, card).background(Color.White, card),
        contentAlignment = Alignment.Center,
    ) {
        if (matrix != null) {
            Canvas(
                Modifier.size(width).semantics { contentDescription = "Pairing code" }.onGloballyPositioned {
                    val at = it.positionInWindow()
                    placed(at.x, at.y, it.size.width)
                },
            ) {
                // Each module's edges fall on whole pixels, so there are
                // no seams and the code is as wide as asked.
                val cell = size.width / matrix.size
                for (row in 0 until matrix.size) for (column in 0 until matrix.size) {
                    if (!matrix[row, column]) continue
                    val left = (column * cell).roundToInt().toFloat()
                    val top = (row * cell).roundToInt().toFloat()
                    val right = ((column + 1) * cell).roundToInt().toFloat()
                    val bottom = ((row + 1) * cell).roundToInt().toFloat()
                    drawRect(Color.Black, Offset(left, top), Size(right - left, bottom - top))
                }
            }
        } else {
            GlyphIcon(Glyph.QR, size = width * 0.4f, tint = Color.Black.copy(alpha = 0.2f))
        }
    }
}

/** The status line: a dot and a few words in a glass capsule, read out as one. */
@Composable
private fun StatusChip(state: PairingState) {
    val status = state.status()
    val colour = when (status.tone) {
        StatusTone.WARNING -> Palette.warning
        StatusTone.BRAND -> Palette.brand
        StatusTone.LIVE -> Palette.live
    }
    Row(
        Modifier.height(Metrics.chipHeight).glassChip().padding(start = 14.dp, end = 18.dp).semantics(mergeDescendants = true) {},
        horizontalArrangement = Arrangement.spacedBy(12.dp), verticalAlignment = Alignment.CenterVertically,
    ) {
        PulsingDot(colour, status.pulses)
        Text(status.text, style = outfit(15, FontWeight.Medium), color = Palette.ink, maxLines = 1)
    }
}
