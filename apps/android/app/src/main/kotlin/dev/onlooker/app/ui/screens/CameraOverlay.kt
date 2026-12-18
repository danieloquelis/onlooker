package dev.onlooker.app.ui.screens

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.onlooker.app.ui.Banner
import dev.onlooker.app.ui.CameraState
import dev.onlooker.app.ui.CaptureMode
import dev.onlooker.app.ui.Stage
import dev.onlooker.app.ui.theme.GlassCircleButton
import dev.onlooker.app.ui.theme.GlassShapes
import dev.onlooker.app.ui.theme.Glyph
import dev.onlooker.app.ui.theme.GlyphIcon
import dev.onlooker.app.ui.theme.Metrics
import dev.onlooker.app.ui.theme.OnlookerTheme
import dev.onlooker.app.ui.theme.Palette
import dev.onlooker.app.ui.theme.StatusDot
import dev.onlooker.app.ui.theme.Tile
import dev.onlooker.app.ui.theme.TileTone
import dev.onlooker.app.ui.theme.Type
import dev.onlooker.app.ui.theme.glass
import dev.onlooker.app.ui.theme.glassChip
import dev.onlooker.app.ui.theme.outfit
import dev.onlooker.app.ui.theme.press

/** Stage changes and banners take this long, in milliseconds. */
private const val CHANGE_MS = 300

/** The white over the picture for the moment a photo is taken. */
private const val FLASH_ALPHA = 0.85f

/**
 * The bottom bar's fill, in the background colour. Not a blur: the picture
 * shows through it, darkened. Chosen by eye.
 */
private const val BAR_ALPHA = 0.62f

/** Digits of equal width, so numbers that change do not shift. */
private const val TABULAR = "tnum"

/**
 * Home: the controls over the picture. The picture itself is behind and
 * fills the screen; this draws nothing where there is no control. The
 * headset pill and the link's numbers at the top, one banner at most under
 * them, and the bar at the bottom.
 */
@Composable
fun CameraOverlay(
    state: CameraState,
    onPairAgain: () -> Unit,
    onDismissBanner: () -> Unit,
    onMode: (CaptureMode) -> Unit,
    onShutter: () -> Unit,
    onLibrary: () -> Unit,
    onSettings: () -> Unit,
    modifier: Modifier = Modifier,
) {
    OnlookerTheme {
        Box(modifier.fillMaxSize()) {
            val flash by animateFloatAsState(if (state.flash) FLASH_ALPHA else 0f, tween(160), label = "flash")
            if (flash > 0f) Box(Modifier.fillMaxSize().background(Color.White.copy(alpha = flash)))

            Column(Modifier.fillMaxSize(), horizontalAlignment = Alignment.CenterHorizontally) {
                Box(Modifier.statusBarsPadding().padding(top = 8.dp)) {
                    if (state.isRecording) {
                        RecordingTag(state.recordingSeconds)
                    } else {
                        TopBar(state, onPairAgain, Modifier.padding(horizontal = 16.dp))
                    }
                }

                // The banner last shown stays drawn while it slides away.
                var shown by remember { mutableStateOf(state.banner) }
                if (state.banner != Banner.NONE) shown = state.banner
                AnimatedVisibility(
                    visible = state.banner != Banner.NONE,
                    enter = slideInVertically(tween(CHANGE_MS)) { -it } + fadeIn(tween(CHANGE_MS)),
                    exit = slideOutVertically(tween(CHANGE_MS)) { -it } + fadeOut(tween(CHANGE_MS)),
                ) {
                    PairAgainBanner(shown, onPairAgain, onDismissBanner, Modifier.padding(start = 16.dp, end = 16.dp, top = 12.dp))
                }

                // The camera only, with the mark: the phone is finding the
                // room, or the first picture is on its way.
                Box(Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) {
                    val waiting = state.stage == Stage.FINDING_ROOM || state.stage == Stage.CONNECTING
                    val label = if (state.stage == Stage.FINDING_ROOM) "Finding the room" else "Waiting for the headset"
                    androidx.compose.animation.AnimatedVisibility(waiting, enter = fadeIn(tween(CHANGE_MS)), exit = fadeOut(tween(CHANGE_MS))) {
                        CircularProgressIndicator(
                            Modifier.size(44.dp).semantics { contentDescription = label },
                            color = Color.White, strokeWidth = 4.dp, trackColor = Color.Transparent,
                        )
                    }
                }

                CameraBar(state, onMode, onShutter, onLibrary, onSettings)
            }
        }
    }
}

/** The headset pill and the link's numbers. */
@Composable
private fun TopBar(state: CameraState, onPairAgain: () -> Unit, modifier: Modifier = Modifier) {
    Row(modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Row(
            Modifier.height(Metrics.chipHeight).glassChip()
                .press(onClickLabel = "Shows the code to pair again", onClick = onPairAgain)
                .semantics { contentDescription = if (state.receiving) "Headset connected" else "Headset not sending" }
                .padding(start = 6.dp, end = 14.dp),
            horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically,
        ) {
            Tile(Glyph.HEADSET, size = 32.dp)
            Text("Headset", Modifier.clearAndSetSemantics {}, style = outfit(15, FontWeight.SemiBold), color = Palette.ink)
            StatusDot(if (state.receiving) Palette.live else Palette.warning)
            GlyphIcon(Glyph.DOWN, size = 14.dp, tint = Palette.ink3)
        }
        Spacer(Modifier.weight(1f))
        if (state.receiving) {
            val numbers = outfit(15, FontWeight.Medium).copy(fontFeatureSettings = TABULAR)
            Row(
                Modifier.height(Metrics.chipHeight).glassChip().padding(horizontal = 16.dp).semantics(mergeDescendants = true) {},
                horizontalArrangement = Arrangement.spacedBy(10.dp), verticalAlignment = Alignment.CenterVertically,
            ) {
                Text("${state.picturesASecond} fps", style = numbers, color = Palette.ink)
                Box(Modifier.size(1.dp, 16.dp).background(Color.White.copy(alpha = 0.25f)))
                Text("${state.delayMs} ms", style = numbers, color = Palette.ink)
            }
        }
    }
}

/** While recording: the time in a red tag, as minutes and seconds. */
@Composable
private fun RecordingTag(seconds: Int) {
    val minutes = seconds / 60
    val rest = seconds % 60
    Box(
        Modifier.height(34.dp).background(Palette.recording, RoundedCornerShape(8.dp)).padding(horizontal = 12.dp)
            .clearAndSetSemantics {
                contentDescription = "Recording"
                stateDescription = if (minutes > 0) "$minutes min $rest s" else "$rest s"
            },
        contentAlignment = Alignment.Center,
    ) {
        Text(
            "%02d:%02d".format(minutes, rest),
            style = outfit(20, FontWeight.Medium).copy(fontFeatureSettings = TABULAR, letterSpacing = 0.5.sp),
            color = Color.White,
        )
    }
}

/**
 * What is drawn may be off, or the headset is not drawing: a banner under
 * the top bar, so filming, the library and settings go on. Only "Lost its
 * place" can be closed without pairing again.
 */
@Composable
private fun PairAgainBanner(banner: Banner, onPairAgain: () -> Unit, onDismiss: () -> Unit, modifier: Modifier = Modifier) {
    val (title, message) = when (banner) {
        Banner.LOST_PLACE -> "Lost its place" to "Content may be off. Pair again to fix it."
        Banner.NOT_LINED_UP -> "Not lined up" to "The headset needs to see the code again."
        Banner.HEADSET_AWAY -> "Headset away" to "Put it on, or open its app."
        Banner.NONE -> return
    }
    Row(
        modifier.fillMaxWidth().glass(GlassShapes.banner).padding(start = 10.dp, end = 8.dp, top = 10.dp, bottom = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Tile(Glyph.ALERT, tone = TileTone.WARN, size = 36.dp)
        Spacer(Modifier.width(12.dp))
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Text(title, style = outfit(15, FontWeight.SemiBold), color = Palette.ink, maxLines = 1, overflow = TextOverflow.Ellipsis)
            Text(message, style = Type.detail, color = Palette.ink2)
        }
        Spacer(Modifier.width(12.dp))
        Box(
            Modifier.height(34.dp).background(Color.White.copy(alpha = 0.16f), CircleShape)
                .press(onClick = onPairAgain).padding(horizontal = 12.dp),
            contentAlignment = Alignment.Center,
        ) {
            Text("Pair again", style = outfit(15, FontWeight.SemiBold), color = Palette.ink, maxLines = 1)
        }
        if (banner == Banner.LOST_PLACE) {
            Box(
                Modifier.size(28.dp, 34.dp).press(onClick = onDismiss).semantics { contentDescription = "Keep filming" },
                contentAlignment = Alignment.Center,
            ) {
                GlyphIcon(Glyph.CLOSE, size = 14.dp, tint = Palette.ink2)
            }
        }
    }
}

/** The bottom bar: modes, the last item, the shutter, settings. */
@Composable
private fun CameraBar(
    state: CameraState, onMode: (CaptureMode) -> Unit, onShutter: () -> Unit, onLibrary: () -> Unit, onSettings: () -> Unit,
) {
    Column(Modifier.fillMaxWidth().background(Palette.background.copy(alpha = BAR_ALPHA))) {
        Box(Modifier.fillMaxWidth().height(1.dp).background(Color.White.copy(alpha = 0.10f)))
        Column(Modifier.fillMaxWidth().navigationBarsPadding(), horizontalAlignment = Alignment.CenterHorizontally) {
            Box(Modifier.padding(top = 16.dp).height(34.dp), contentAlignment = Alignment.Center) {
                if (state.isRecording) {
                    // The dropped count only when there is something to say.
                    Text(
                        if (state.dropped > 0) "Recording · ${state.dropped} dropped" else "Recording",
                        style = outfit(13, FontWeight.Medium).copy(fontFeatureSettings = TABULAR),
                        color = Color.White.copy(alpha = 0.6f),
                    )
                } else {
                    Row(horizontalArrangement = Arrangement.spacedBy(26.dp)) {
                        ModeItem("PHOTO", state.mode == CaptureMode.PHOTO) { onMode(CaptureMode.PHOTO) }
                        ModeItem("VIDEO", state.mode == CaptureMode.VIDEO) { onMode(CaptureMode.VIDEO) }
                    }
                }
            }
            Row(
                Modifier.fillMaxWidth()
                    .padding(start = Metrics.barSideInset, end = Metrics.barSideInset, top = 12.dp, bottom = Metrics.barBottomInset),
                horizontalArrangement = Arrangement.SpaceBetween, verticalAlignment = Alignment.CenterVertically,
            ) {
                // While recording the side buttons are gone but keep their space.
                if (state.isRecording) {
                    Spacer(Modifier.size(Metrics.barButtonSize))
                } else {
                    LastItemButton(state.lastItem, onLibrary)
                }
                ShutterButton(state.mode, state.isRecording, onShutter)
                if (state.isRecording) {
                    Spacer(Modifier.size(Metrics.barButtonSize))
                } else {
                    GlassCircleButton(Glyph.SLIDERS, "Settings", onSettings, size = Metrics.barButtonSize)
                }
            }
        }
    }
}

@Composable
private fun ModeItem(title: String, selected: Boolean, onClick: () -> Unit) {
    Text(
        title,
        Modifier.selectable(
            selected = selected, interactionSource = remember { MutableInteractionSource() }, indication = null,
            role = Role.Tab, onClick = onClick,
        ).padding(horizontal = 2.dp, vertical = 4.dp),
        style = outfit(14, FontWeight.SemiBold).copy(letterSpacing = 1.2.sp),
        color = if (selected) Color.White else Color.White.copy(alpha = 0.55f),
    )
}

/**
 * White ring; inside, a white disc for a photo, a red one for a video, a
 * red square while recording.
 */
@Composable
private fun ShutterButton(mode: CaptureMode, isRecording: Boolean, onClick: () -> Unit) {
    val inner by animateDpAsState(if (isRecording) 30.dp else 62.dp, tween(CHANGE_MS), label = "shutter size")
    val corner by animateDpAsState(if (isRecording) 7.dp else 31.dp, tween(CHANGE_MS), label = "shutter corner")
    val label = when {
        mode == CaptureMode.PHOTO -> "Take photo"
        isRecording -> "Stop recording"
        else -> "Start recording"
    }
    Box(
        Modifier.size(Metrics.shutterSize).border(4.dp, Color.White, CircleShape).press(onClick = onClick)
            .semantics { contentDescription = label },
        contentAlignment = Alignment.Center,
    ) {
        Box(
            Modifier.size(inner)
                .background(if (mode == CaptureMode.PHOTO) Color.White else Palette.recording, RoundedCornerShape(corner)),
        )
    }
}
