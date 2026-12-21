package dev.onlooker.app.ui.screens

import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.onClick
import androidx.compose.ui.semantics.role
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import dev.onlooker.app.ui.LibraryFilter
import dev.onlooker.app.ui.LibraryItemUi
import dev.onlooker.app.ui.theme.Glyph
import dev.onlooker.app.ui.theme.GlyphIcon
import dev.onlooker.app.ui.theme.Metrics
import dev.onlooker.app.ui.theme.OnlookerTheme
import dev.onlooker.app.ui.theme.Palette
import dev.onlooker.app.ui.theme.TextAction
import dev.onlooker.app.ui.theme.Tile
import dev.onlooker.app.ui.theme.TileTone
import dev.onlooker.app.ui.theme.Type
import dev.onlooker.app.ui.theme.outfit
import dev.onlooker.app.ui.theme.press

/**
 * The photos and videos taken. `items` is what the filter leaves, in the
 * order to show: this screen does not filter or sort.
 */
@Composable
fun LibraryScreen(
    items: List<LibraryItemUi>,
    filter: LibraryFilter,
    onFilter: (LibraryFilter) -> Unit,
    onOpen: (LibraryItemUi) -> Unit,
    onDone: () -> Unit,
    modifier: Modifier = Modifier,
) {
    OnlookerTheme {
        Column(modifier.fillMaxSize().background(Palette.background).windowInsetsPadding(WindowInsets.safeDrawing)) {
            SheetTopBar("Library", trailing = { TextAction("Done", onDone) })
            FilterPicker(filter, onFilter, Modifier.padding(horizontal = 16.dp, vertical = 8.dp))
            if (items.isEmpty()) {
                Column(
                    Modifier.fillMaxSize().verticalScroll(rememberScrollState())
                        .padding(start = Metrics.screenPadding, end = Metrics.screenPadding, top = 120.dp),
                    Arrangement.spacedBy(12.dp), Alignment.CenterHorizontally,
                ) {
                    Tile(Glyph.PHOTOS, tone = TileTone.GLASS, size = 64.dp)
                    Text("Nothing yet", Modifier.semantics { heading() }, style = Type.sectionTitle, color = Palette.ink)
                    Text(
                        "Photos and videos you take show up here.",
                        style = Type.body, color = Palette.ink2, textAlign = TextAlign.Center,
                    )
                }
            } else {
                LazyVerticalGrid(
                    GridCells.Adaptive(minSize = 110.dp), Modifier.fillMaxSize(),
                    contentPadding = PaddingValues(horizontal = 4.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp), horizontalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    items(items, key = { it.id }) { item -> Thumbnail(item) { onOpen(item) } }
                }
            }
        }
    }
}

/** All / Photos / Videos, as one control with the chosen part lit. */
@Composable
private fun FilterPicker(filter: LibraryFilter, onFilter: (LibraryFilter) -> Unit, modifier: Modifier = Modifier) {
    val shape = RoundedCornerShape(11.dp)
    Row(modifier.fillMaxWidth().height(36.dp).clip(shape).background(Color.White.copy(alpha = 0.10f)).padding(2.dp)) {
        for (option in LibraryFilter.entries) {
            val selected = option == filter
            Box(
                Modifier.weight(1f).fillMaxSize().clip(RoundedCornerShape(9.dp))
                    .background(if (selected) Color.White.copy(alpha = 0.22f) else Color.Transparent)
                    .selectable(
                        selected = selected, interactionSource = remember { MutableInteractionSource() }, indication = null,
                        role = Role.Tab, onClick = { onFilter(option) },
                    ),
                contentAlignment = Alignment.Center,
            ) {
                Text(
                    when (option) {
                        LibraryFilter.ALL -> "All"
                        LibraryFilter.PHOTOS -> "Photos"
                        LibraryFilter.VIDEOS -> "Videos"
                    },
                    style = outfit(14, if (selected) FontWeight.SemiBold else FontWeight.Medium), color = Palette.ink,
                )
            }
        }
    }
}

/** One item's picture, three wide to four high, with the video glyph on a video. */
@Composable
private fun Thumbnail(item: LibraryItemUi, onClick: () -> Unit) {
    Box(
        Modifier.fillMaxWidth().aspectRatio(3f / 4f).clip(RoundedCornerShape(6.dp)).background(Color.White.copy(alpha = 0.08f))
            .press(onClick = onClick)
            .semantics {
                contentDescription = if (item.isVideo) "Video" else "Photo"
                stateDescription = item.dateText
            },
    ) {
        if (item.thumbnail != null) {
            Image(item.thumbnail.asImageBitmap(), contentDescription = null, Modifier.fillMaxSize(), contentScale = ContentScale.Crop)
        }
        if (item.isVideo) {
            // The glyph's dark copy keeps it readable on a bright picture.
            Box(Modifier.align(Alignment.BottomStart).padding(6.dp)) {
                GlyphIcon(Glyph.VIDEO, Modifier.padding(top = 1.dp), 16.dp, Color.Black.copy(alpha = 0.45f))
                GlyphIcon(Glyph.VIDEO, size = 16.dp, tint = Color.White)
            }
        }
    }
}
