package dev.onlooker.app.ui.screens

import android.graphics.Bitmap
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import dev.onlooker.app.ui.theme.BrandGlow
import dev.onlooker.app.ui.theme.Glyph
import dev.onlooker.app.ui.theme.GlyphIcon
import dev.onlooker.app.ui.theme.Metrics
import dev.onlooker.app.ui.theme.OnlookerTheme
import dev.onlooker.app.ui.theme.Palette
import dev.onlooker.app.ui.theme.Superellipse
import dev.onlooker.app.ui.theme.Type
import dev.onlooker.app.ui.theme.press

/**
 * A whole screen of the app's own: the background, the violet light when
 * `glow` is set, and the content inside the system bars and the screen's
 * padding.
 */
@Composable
internal fun AppScreen(glow: Boolean, modifier: Modifier = Modifier, content: @Composable BoxScope.() -> Unit) {
    OnlookerTheme {
        Box(modifier.fillMaxSize().background(Palette.background)) {
            if (glow) BrandGlow()
            Box(
                Modifier.fillMaxSize().windowInsetsPadding(WindowInsets.safeDrawing).padding(Metrics.screenPadding),
                content = content,
            )
        }
    }
}

/** The bar at the top of a sheet: the title in the middle, a word either side. */
@Composable
internal fun SheetTopBar(
    title: String, modifier: Modifier = Modifier,
    leading: @Composable () -> Unit = {}, trailing: @Composable () -> Unit = {},
) {
    Box(modifier.fillMaxWidth().height(52.dp).padding(horizontal = 12.dp)) {
        Box(Modifier.align(Alignment.CenterStart)) { leading() }
        Text(
            title, Modifier.align(Alignment.Center).padding(horizontal = 76.dp).semantics { heading() },
            style = Type.label, color = Palette.ink, maxLines = 1, overflow = TextOverflow.Ellipsis,
        )
        Box(Modifier.align(Alignment.CenterEnd)) { trailing() }
    }
}

/** The last photo or video, at the camera bar's side button size; opens the library. */
@Composable
internal fun LastItemButton(thumbnail: Bitmap?, onClick: () -> Unit, modifier: Modifier = Modifier) {
    Box(
        modifier.size(Metrics.barButtonSize).clip(Superellipse).press(onClick = onClick)
            .semantics { contentDescription = "Photos and videos" },
        contentAlignment = Alignment.Center,
    ) {
        if (thumbnail != null) {
            Image(thumbnail.asImageBitmap(), contentDescription = null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
        } else {
            Box(Modifier.fillMaxSize().background(Color.White.copy(alpha = 0.12f)))
            GlyphIcon(Glyph.PHOTOS, size = 22.dp, tint = Palette.ink2)
        }
    }
}
