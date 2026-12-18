package dev.onlooker.app.ui.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.defaultMinSize
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import dev.onlooker.app.ui.LinkState
import dev.onlooker.app.ui.Permission
import dev.onlooker.app.ui.Quality
import dev.onlooker.app.ui.SettingsState
import dev.onlooker.app.ui.SoundChoice
import dev.onlooker.app.ui.theme.Glyph
import dev.onlooker.app.ui.theme.GlyphIcon
import dev.onlooker.app.ui.theme.OnlookerTheme
import dev.onlooker.app.ui.theme.Palette
import dev.onlooker.app.ui.theme.TextAction
import dev.onlooker.app.ui.theme.Tile
import dev.onlooker.app.ui.theme.TileTone
import dev.onlooker.app.ui.theme.Type
import dev.onlooker.app.ui.theme.press

/** A group of rows: its fill over the background, and the line between rows. */
private val groupFill = Color.White.copy(alpha = 0.08f)
private val rowLine = Color.White.copy(alpha = 0.10f)
private val groupShape = RoundedCornerShape(24.dp)

/** The headset, recording quality and sound, what was allowed, and about. */
@Composable
fun SettingsScreen(
    state: SettingsState,
    onPairAgain: () -> Unit,
    onQuality: (Quality) -> Unit,
    onSound: (SoundChoice) -> Unit,
    onOpenSystemSettings: () -> Unit,
    onDone: () -> Unit,
    modifier: Modifier = Modifier,
) {
    OnlookerTheme {
        Column(modifier.fillMaxSize().background(Palette.background).windowInsetsPadding(WindowInsets.safeDrawing)) {
            SheetTopBar("Settings", trailing = { TextAction("Done", onDone) })
            Column(
                Modifier.weight(1f).verticalScroll(rememberScrollState()).padding(horizontal = 16.dp).padding(bottom = 24.dp),
            ) {
                Section("Headset") {
                    SettingRow(Glyph.HEADSET, "Headset") {
                        Text(headsetText(state.headset), style = Type.body, color = Palette.ink2, textAlign = TextAlign.End)
                    }
                    ActionRow("Pair again", onPairAgain)
                }
                Section(
                    "Recording",
                    // Only what is wrong; the rows say the rest.
                    footer = if (state.phoneSoundIsOff) {
                        "The microphone is off for Onlooker, so videos have no sound from this phone."
                    } else {
                        null
                    },
                ) {
                    ChoiceRow(Glyph.VIDEO, "Quality", Quality.entries, state.quality, ::qualityText, onQuality)
                    ChoiceRow(Glyph.SOUND, "Sound", SoundChoice.entries, state.sound, ::soundText, onSound)
                }
                Section("Allowed") {
                    SettingRow(Glyph.CAMERA, "Camera") { PermissionText(state.camera) }
                    SettingRow(Glyph.MICROPHONE, "Microphone") { PermissionText(state.microphone) }
                    ActionRow("Change in Settings", onOpenSystemSettings)
                }
                Section(
                    "About",
                    footer = "Onlooker is open source, under the MIT licence. The Outfit typeface is under the SIL Open Font License.",
                ) {
                    ValueRow("Version", state.appVersion)
                    ValueRow("Core", state.coreVersion)
                    ValueRow("Phone", state.phone)
                }
            }
        }
    }
}

private fun headsetText(link: LinkState) = when (link) {
    LinkState.NO_NETWORK -> "No Wi-Fi"
    LinkState.WAITING -> "Not paired"
    LinkState.CONNECTED -> "Paired, waiting for pictures"
    LinkState.RECEIVING -> "Paired"
}

private fun qualityText(quality: Quality) = when (quality) {
    Quality.STANDARD -> "Standard"
    Quality.HIGH -> "High"
}

private fun soundText(sound: SoundChoice) = when (sound) {
    SoundChoice.BOTH -> "Both"
    SoundChoice.HEADSET -> "Headset"
    SoundChoice.PHONE -> "Phone"
}

@Composable
private fun PermissionText(state: Permission) {
    when (state) {
        Permission.ALLOWED -> Text("Allowed", style = Type.body, color = Palette.live)
        Permission.DENIED -> Text("Off", style = Type.body, color = Palette.warning)
        Permission.NOT_ASKED -> Text("Not asked", style = Type.body, color = Palette.ink2)
    }
}

/** A titled group of rows, with a line of small print under it when there is one. */
@Composable
private fun Section(title: String, footer: String? = null, rows: @Composable () -> Unit) {
    Text(
        title, Modifier.padding(start = 16.dp, top = 24.dp, bottom = 8.dp).semantics { heading() },
        style = Type.caption, color = Palette.ink3,
    )
    Column(Modifier.fillMaxWidth().clip(groupShape).background(groupFill)) {
        rows()
    }
    if (footer != null) {
        Text(footer, Modifier.padding(start = 16.dp, end = 16.dp, top = 8.dp), style = Type.detail, color = Palette.ink3)
    }
}

/** The frame every row shares: its height, its padding, and the line under it. */
@Composable
private fun RowFrame(modifier: Modifier = Modifier, content: @Composable () -> Unit) {
    Column(modifier.fillMaxWidth()) {
        Row(
            Modifier.fillMaxWidth().defaultMinSize(minHeight = 54.dp).padding(horizontal = 14.dp, vertical = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            content()
        }
        Box(Modifier.fillMaxWidth().padding(start = 14.dp).height(1.dp).background(rowLine))
    }
}

/** A glass tile, a title, and what stands at the row's end. Read out as one. */
@Composable
private fun SettingRow(glyph: Glyph, title: String, modifier: Modifier = Modifier, trailing: @Composable () -> Unit) {
    RowFrame(modifier.semantics(mergeDescendants = true) {}) {
        Tile(glyph, tone = TileTone.GLASS, size = 32.dp)
        Text(title, Modifier.padding(start = 12.dp, end = 12.dp), style = Type.body, color = Palette.ink)
        Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.CenterEnd) { trailing() }
    }
}

/** A row that is a button, in the brand colour. */
@Composable
private fun ActionRow(title: String, onClick: () -> Unit) {
    RowFrame(Modifier.press(onClick = onClick)) {
        Text(title, style = Type.body, color = Palette.brand)
    }
}

/** A name and its value, as the version rows. */
@Composable
private fun ValueRow(title: String, value: String) {
    RowFrame(Modifier.semantics(mergeDescendants = true) {}) {
        Text(title, style = Type.body, color = Palette.ink)
        Text(value, Modifier.fillMaxWidth().padding(start = 12.dp), style = Type.body, color = Palette.ink2, textAlign = TextAlign.End)
    }
}

/** A row that opens a menu to pick one of `options`. */
@Composable
private fun <T> ChoiceRow(
    glyph: Glyph, title: String, options: List<T>, selected: T, text: (T) -> String, onPick: (T) -> Unit,
) {
    var open by remember { mutableStateOf(false) }
    Box {
        SettingRow(glyph, title, Modifier.press(onClick = { open = true })) {
            Row(horizontalArrangement = Arrangement.spacedBy(4.dp), verticalAlignment = Alignment.CenterVertically) {
                Text(text(selected), style = Type.body, color = Palette.ink2)
                GlyphIcon(Glyph.DOWN, size = 14.dp, tint = Palette.ink3)
            }
        }
        Box(Modifier.align(Alignment.TopEnd)) {
            DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
                for (option in options) {
                    DropdownMenuItem(
                        text = { Text(text(option), style = Type.body) },
                        onClick = {
                            open = false
                            onPick(option)
                        },
                        trailingIcon = {
                            if (option == selected) GlyphIcon(Glyph.CHECK, size = 18.dp) else Spacer(Modifier.height(18.dp))
                        },
                    )
                }
            }
        }
    }
}
