package dev.onlooker.app.ui.screens

import android.graphics.Bitmap
import android.net.Uri
import android.view.Gravity
import android.view.ViewGroup
import android.widget.FrameLayout
import android.widget.MediaController
import android.widget.VideoView
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import dev.onlooker.app.ui.LibraryItemUi
import dev.onlooker.app.ui.theme.OnlookerTheme
import dev.onlooker.app.ui.theme.Palette
import dev.onlooker.app.ui.theme.TextAction
import dev.onlooker.app.ui.theme.Type
import dev.onlooker.app.ui.theme.glassChip

/**
 * One photo or video: look at it, share it, save it to the gallery, delete
 * it. `photo` is the picture for a photo; `videoUri` is the file for a
 * video. `toast` is a line to show for a moment at the top, such as "Saved
 * to gallery" or "Couldn't save to gallery"; null for none. `onDelete` is
 * called once the person has confirmed.
 */
@Composable
fun ViewerScreen(
    item: LibraryItemUi,
    photo: Bitmap?,
    videoUri: Uri?,
    toast: String?,
    onClose: () -> Unit,
    onShare: () -> Unit,
    onSave: () -> Unit,
    onDelete: () -> Unit,
    modifier: Modifier = Modifier,
) {
    var confirmsDelete by remember { mutableStateOf(false) }
    OnlookerTheme {
        Box(modifier.fillMaxSize().background(Color.Black).windowInsetsPadding(WindowInsets.safeDrawing)) {
            Column(Modifier.fillMaxSize()) {
                SheetTopBar(item.dateText, leading = { TextAction("Close", onClose) })
                Box(Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) {
                    if (item.isVideo) {
                        if (videoUri != null) key(videoUri) { VideoPlayer(videoUri) }
                    } else if (photo != null) {
                        Image(photo.asImageBitmap(), contentDescription = "Photo", Modifier.fillMaxSize(), contentScale = ContentScale.Fit)
                    }
                }
                Row(
                    Modifier.fillMaxWidth().height(56.dp).padding(horizontal = 12.dp),
                    Arrangement.SpaceBetween, Alignment.CenterVertically,
                ) {
                    TextAction("Share", onShare)
                    TextAction("Save to gallery", onSave)
                    TextAction("Delete", { confirmsDelete = true }, colour = Palette.recording)
                }
            }

            // The line last shown stays drawn while it slides away.
            var shown by remember { mutableStateOf(toast.orEmpty()) }
            if (toast != null) shown = toast
            AnimatedVisibility(
                visible = toast != null, modifier = Modifier.align(Alignment.TopCenter).padding(top = 8.dp),
                enter = slideInVertically(tween(300)) { -it } + fadeIn(tween(300)),
                exit = slideOutVertically(tween(300)) { -it } + fadeOut(tween(300)),
            ) {
                Box(Modifier.height(40.dp).glassChip().padding(horizontal = 16.dp), contentAlignment = Alignment.Center) {
                    Text(shown, style = Type.label, color = Palette.ink, maxLines = 1)
                }
            }
        }

        if (confirmsDelete) {
            AlertDialog(
                onDismissRequest = { confirmsDelete = false },
                title = { Text("Delete this from Onlooker?", style = Type.label) },
                text = { Text("Copies already saved to the gallery stay there.", style = Type.detail) },
                confirmButton = {
                    TextAction(
                        "Delete",
                        {
                            confirmsDelete = false
                            onDelete()
                        },
                        colour = Palette.recording,
                    )
                },
                dismissButton = { TextAction("Cancel", { confirmsDelete = false }) },
            )
        }
    }
}

/**
 * A video, played by the system's own view with its controls. It starts
 * when it is ready and stops when this leaves the screen.
 */
@Composable
private fun VideoPlayer(uri: Uri) {
    AndroidView(
        modifier = Modifier.fillMaxSize(),
        factory = { context ->
            val video = VideoView(context)
            video.setMediaController(MediaController(context).apply { setAnchorView(video) })
            video.setVideoURI(uri)
            video.setOnPreparedListener { video.start() }
            // The view sizes itself to the video's shape; the frame keeps it in the middle.
            FrameLayout(context).apply {
                addView(
                    video,
                    FrameLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT, Gravity.CENTER),
                )
            }
        },
        onRelease = { frame -> (frame.getChildAt(0) as? VideoView)?.stopPlayback() },
    )
}
