package dev.onlooker.app.pairing

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInWindow
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import kotlin.math.roundToInt

/** The white around the code, as a share of its width: a little over the four modules a reader wants. */
private const val QUIET_SHARE = 0.12f

/**
 * The pairing screen: the code at its stated size at the centre of the
 * display, and one line that says where things stand. What is behind it
 * shows through, darkened.
 *
 * `text` is what the code holds, or null when there is none to show.
 * `displayWidthMm` is the display's width across, from the phone's profile.
 * `placed` is told where the code is, in the window's pixels: left, top,
 * width.
 */
@Composable
fun PairingScreen(
    text: String?, displayWidthMm: Double, status: String, footer: String, modifier: Modifier = Modifier,
    placed: (Float, Float, Int) -> Unit = { _, _, _ -> },
) {
    // The window covers the display, so its pixels across are the
    // display's, whatever resolution the phone is set to. The pixels are
    // square, so the same number serves down the screen.
    val pixelsAcross = LocalWindowInfo.current.containerSize.width
    val widthPixels = (PairingSession.QR_MM * pixelsAcross / displayWidthMm).roundToInt()
    val density = LocalDensity.current
    val width = with(density) { widthPixels.toDp() }
    val matrix = remember(text) { text?.let(QrMatrix::of) }

    // The camera's image is behind; dark enough for the words to read.
    Box(modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.6f))) {
        Box(
            Modifier.align(Alignment.Center)
                .size(width * (1 + 2 * QUIET_SHARE))
                .background(Color.White, RoundedCornerShape(24.dp)),
            contentAlignment = Alignment.Center,
        ) {
            if (matrix != null) {
                Canvas(Modifier.size(width).onGloballyPositioned {
                    val at = it.positionInWindow()
                    placed(at.x, at.y, it.size.width)
                }) {
                    // Each module's edges fall on whole pixels, so there
                    // are no seams and the code is as wide as asked.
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
            }
        }
        Text(
            status,
            Modifier.align(Alignment.TopCenter).statusBarsPadding().padding(top = 48.dp, start = 24.dp, end = 24.dp),
            color = Color.White, style = MaterialTheme.typography.titleMedium, textAlign = TextAlign.Center,
        )
        Text(
            footer,
            Modifier.align(Alignment.BottomCenter).navigationBarsPadding().padding(24.dp),
            color = Color.White.copy(alpha = 0.5f), style = MaterialTheme.typography.bodySmall,
        )
    }
}
