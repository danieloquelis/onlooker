package dev.onlooker.app.ui.theme

import androidx.compose.material3.LocalContentColor
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.ExperimentalTextApi
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontVariation
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.onlooker.app.R

// The look, as the iPhone app has it (apps/ios/DESIGN.md, "Rules"). Every
// colour, size and type style the screens use comes from here. Dark only.

object Palette {
    val background = Color(0xFF0A0A0F)
    val ink = Color.White
    val ink2 = Color.White.copy(alpha = 0.68f)
    val ink3 = Color.White.copy(alpha = 0.45f)

    /** The one brand colour. */
    val brand = Color(0xFF8B7CFF)

    // Status only.
    val live = Color(0xFF5BD69A)
    val recording = Color(0xFFFF453A)
    val warning = Color(0xFFFFB340)
}

/** Outfit is one variable font: each weight is the same file with its weight axis set. */
@OptIn(ExperimentalTextApi::class)
private fun outfitFont(weight: Int) = Font(
    R.font.outfit, FontWeight(weight),
    variationSettings = FontVariation.Settings(FontVariation.weight(weight)),
)

/** 700 for titles, 600 for labels and buttons, 400 for body, 500 for numbers and chips. */
val Outfit = FontFamily(outfitFont(400), outfitFont(500), outfitFont(600), outfitFont(700))

/** Outfit at a size the named styles do not cover. Sizes scale with the system's font size. */
fun outfit(size: Int, weight: FontWeight = FontWeight.Normal) =
    TextStyle(fontFamily = Outfit, fontWeight = weight, fontSize = size.sp)

object Type {
    val displayTitle = outfit(38, FontWeight.Bold).copy(lineHeight = 42.sp, letterSpacing = (-1).sp)
    val screenTitle = outfit(34, FontWeight.Bold).copy(letterSpacing = (-0.8).sp)
    val sectionTitle = outfit(26, FontWeight.SemiBold).copy(lineHeight = 31.sp)
    val label = outfit(17, FontWeight.SemiBold)
    val body = outfit(17).copy(lineHeight = 23.sp)
    val detail = outfit(14).copy(lineHeight = 19.sp)
    val caption = outfit(13, FontWeight.SemiBold)
    val button = outfit(18, FontWeight.SemiBold)
}

object Metrics {
    val screenPadding = 24.dp
    val cardRadius = 28.dp
    val buttonHeight = 58.dp
    val buttonRadius = 24.dp
    val chipHeight = 44.dp

    // The camera bar's row: the shutter, and the buttons either side of it.
    // The pairing screen puts the library and settings at the same places.
    val shutterSize = 78.dp
    val barButtonSize = 54.dp
    val barSideInset = 32.dp
    val barBottomInset = 28.dp
}

private val colours = darkColorScheme(
    primary = Palette.brand,
    onPrimary = Color.White,
    background = Palette.background,
    onBackground = Palette.ink,
    surface = Palette.background,
    onSurface = Palette.ink,
    surfaceContainer = Color(0xFF1C1C24),
    surfaceContainerHigh = Color(0xFF22222B),
    onSurfaceVariant = Palette.ink2,
    error = Palette.recording,
)

private val typography = Typography().run {
    copy(
        displayLarge = displayLarge.copy(fontFamily = Outfit),
        displayMedium = displayMedium.copy(fontFamily = Outfit),
        displaySmall = displaySmall.copy(fontFamily = Outfit),
        headlineLarge = headlineLarge.copy(fontFamily = Outfit),
        headlineMedium = headlineMedium.copy(fontFamily = Outfit),
        headlineSmall = headlineSmall.copy(fontFamily = Outfit),
        titleLarge = titleLarge.copy(fontFamily = Outfit),
        titleMedium = titleMedium.copy(fontFamily = Outfit),
        titleSmall = titleSmall.copy(fontFamily = Outfit),
        bodyLarge = bodyLarge.copy(fontFamily = Outfit),
        bodyMedium = bodyMedium.copy(fontFamily = Outfit),
        bodySmall = bodySmall.copy(fontFamily = Outfit),
        labelLarge = labelLarge.copy(fontFamily = Outfit),
        labelMedium = labelMedium.copy(fontFamily = Outfit),
        labelSmall = labelSmall.copy(fontFamily = Outfit),
    )
}

/**
 * The app's colours and type for Material's own parts (menus, dialogs), and
 * white as the colour text takes when none is given. Every screen wraps
 * itself in it.
 */
@Composable
fun OnlookerTheme(content: @Composable () -> Unit) {
    MaterialTheme(colorScheme = colours, typography = typography) {
        CompositionLocalProvider(LocalContentColor provides Palette.ink, content = content)
    }
}
