package dev.onlooker.app.ui.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.defaultMinSize
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import dev.onlooker.app.ui.Permission
import dev.onlooker.app.ui.PermissionsState
import dev.onlooker.app.ui.theme.CapsuleButton
import dev.onlooker.app.ui.theme.Glyph
import dev.onlooker.app.ui.theme.GlyphIcon
import dev.onlooker.app.ui.theme.Palette
import dev.onlooker.app.ui.theme.PrimaryButton
import dev.onlooker.app.ui.theme.SecondaryButton
import dev.onlooker.app.ui.theme.Tile
import dev.onlooker.app.ui.theme.Type
import dev.onlooker.app.ui.theme.glass
import dev.onlooker.app.ui.theme.glassCard
import dev.onlooker.app.ui.theme.outfit

/** First launch: what the app does. */
@Composable
fun WelcomeScreen(onStart: () -> Unit, modifier: Modifier = Modifier) {
    AppScreen(glow = true, modifier) {
        Column(Modifier.fillMaxSize()) {
            Column(Modifier.weight(1f).verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.Bottom) {
                Tile(Glyph.HEADSET, size = 88.dp)
                Spacer(Modifier.height(28.dp))
                Text("Film what the headset shows", Modifier.semantics { heading() }, style = Type.displayTitle, color = Palette.ink)
                Spacer(Modifier.height(14.dp))
                Text(
                    "Point your phone at someone wearing a headset. What they see shows up in your video.",
                    style = Type.body, color = Palette.ink2,
                )
                Spacer(Modifier.height(24.dp))
                Text("Free · Open source · No account", style = Type.caption, color = Palette.ink3)
            }
            Spacer(Modifier.height(40.dp))
            PrimaryButton("Start", onStart)
        }
    }
}

/**
 * The camera, asked for with its reason, and the microphone, which filming
 * does not need. Continue works once the camera is allowed.
 */
@Composable
fun PermissionsScreen(
    state: PermissionsState,
    onAllowCamera: () -> Unit,
    onAllowMicrophone: () -> Unit,
    onOpenSettings: () -> Unit,
    onContinue: () -> Unit,
    modifier: Modifier = Modifier,
) {
    AppScreen(glow = true, modifier) {
        Column(Modifier.fillMaxSize(), verticalArrangement = Arrangement.spacedBy(20.dp)) {
            Column(Modifier.weight(1f).verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(20.dp)) {
                Column(Modifier.padding(top = 40.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    Text("Permissions", Modifier.semantics { heading() }, style = Type.screenTitle, color = Palette.ink)
                    Text("Android will ask you to confirm each one.", style = Type.body, color = Palette.ink2)
                }
                PermissionCard(
                    Glyph.CAMERA, "Camera", "Films with the back camera and keeps track of where the phone is.",
                    state.camera, onAllowCamera,
                )
                PermissionCard(
                    Glyph.MICROPHONE, "Microphone", "Adds voices and the room to your videos. You can leave it off.",
                    state.microphone, onAllowMicrophone,
                )
                Row(Modifier.padding(horizontal = 6.dp), Arrangement.spacedBy(10.dp), Alignment.CenterVertically) {
                    GlyphIcon(Glyph.SHIELD, size = 18.dp, tint = Palette.ink2)
                    Text("Videos stay on your phone. No account. Nothing is uploaded.", style = Type.detail, color = Palette.ink2)
                }
            }
            if (state.camera == Permission.DENIED) SecondaryButton("Open Settings", onOpenSettings)
            PrimaryButton("Continue", onContinue, enabled = state.canContinue)
        }
    }
}

@Composable
private fun PermissionCard(glyph: Glyph, title: String, reason: String, state: Permission, onAllow: () -> Unit) {
    Row(
        Modifier.fillMaxWidth().glassCard().padding(start = 12.dp, end = 14.dp, top = 14.dp, bottom = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Tile(glyph, size = 48.dp)
        Spacer(Modifier.width(14.dp))
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
            Text(title, style = Type.label, color = Palette.ink)
            Text(reason, style = Type.detail, color = Palette.ink2)
        }
        Spacer(Modifier.width(8.dp))
        when (state) {
            Permission.NOT_ASKED -> CapsuleButton("Allow", onAllow)
            Permission.ALLOWED -> StateTag("Allowed", Palette.live)
            Permission.DENIED -> StateTag("Off", Palette.warning)
        }
    }
}

/** A permission's state as a tinted capsule. */
@Composable
private fun StateTag(text: String, colour: Color) {
    Box(
        Modifier.defaultMinSize(minHeight = 34.dp).background(colour.copy(alpha = 0.16f), CircleShape).padding(horizontal = 12.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, style = outfit(14, FontWeight.SemiBold), color = colour)
    }
}

/** The camera was refused: nothing can be filmed until it is turned on. */
@Composable
fun CameraRefusedScreen(onOpenSettings: () -> Unit, modifier: Modifier = Modifier) {
    AppScreen(glow = true, modifier) {
        Column(Modifier.fillMaxSize(), Arrangement.spacedBy(16.dp), Alignment.CenterHorizontally) {
            Column(
                Modifier.weight(1f).verticalScroll(rememberScrollState()),
                Arrangement.spacedBy(16.dp, Alignment.CenterVertically), Alignment.CenterHorizontally,
            ) {
                Box {
                    Tile(Glyph.CAMERA, size = 96.dp)
                    // The red cross on the tile's top right corner.
                    Box(
                        Modifier.align(Alignment.TopEnd).offset(x = 8.dp, y = (-8).dp).size(34.dp)
                            .background(Palette.recording, CircleShape).border(3.dp, Palette.background, CircleShape),
                        contentAlignment = Alignment.Center,
                    ) {
                        GlyphIcon(Glyph.CLOSE, size = 14.dp, tint = Color.White)
                    }
                }
                Text(
                    "No camera access", Modifier.padding(top = 8.dp).semantics { heading() },
                    style = Type.sectionTitle, color = Palette.ink, textAlign = TextAlign.Center,
                )
                Text(
                    "Onlooker can't film without it. Turn it on in Settings.",
                    style = Type.body, color = Palette.ink2, textAlign = TextAlign.Center,
                )
            }
            Column(
                Modifier.fillMaxWidth().glass(RoundedCornerShape(24.dp)).padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Step(1, "Open Settings")
                Step(2, "Turn on Camera")
            }
            PrimaryButton("Open Settings", onOpenSettings)
        }
    }
}

@Composable
private fun Step(number: Int, text: String) {
    Row(horizontalArrangement = Arrangement.spacedBy(10.dp), verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(24.dp).background(Color.White.copy(alpha = 0.14f), CircleShape), contentAlignment = Alignment.Center) {
            Text(number.toString(), style = outfit(13, FontWeight.Bold), color = Palette.ink)
        }
        Text(text, style = outfit(15), color = Palette.ink)
    }
}

/** A screen that only says something: a tile, a title and a message. */
@Composable
fun MessageScreen(glyph: Glyph, title: String, message: String, modifier: Modifier = Modifier) {
    AppScreen(glow = true, modifier) {
        Column(
            Modifier.fillMaxSize().verticalScroll(rememberScrollState()),
            Arrangement.spacedBy(16.dp, Alignment.CenterVertically), Alignment.CenterHorizontally,
        ) {
            Tile(glyph, size = 96.dp)
            Text(
                title, Modifier.padding(top = 8.dp).semantics { heading() },
                style = Type.sectionTitle, color = Palette.ink, textAlign = TextAlign.Center,
            )
            Text(message, style = Type.body, color = Palette.ink2, textAlign = TextAlign.Center)
        }
    }
}
