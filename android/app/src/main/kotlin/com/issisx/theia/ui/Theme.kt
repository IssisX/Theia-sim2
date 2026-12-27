package com.issisx.theia.ui

import androidx.compose.foundation.text.BasicText
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shadow
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.sp

internal object Ink {
    val black = Color(0xFF000000)
    val panel = Color(0xFF0B0F12)
    /** A step above the panel, for pressed controls and inset fields. */
    val raised = Color(0xFF141B20)
    val line = Color(0xFF1F282F)
    /** Control outlines, brighter than hairlines so a button reads as one. */
    val edge = Color(0xFF33414B)
    /** Behind the one choice that is in force, in a row of choices. */
    val picked = Color(0xFF465966)
    val text = Color(0xFFEAF0F3)
    val soft = Color(0xFFA3B3BD)
    val faint = Color(0xFF6E7F89)
    /** Solid for the one thing to press next, a line or a tick for what is set. */
    val amber = Color(0xFFF4B63F)
    val amberPressed = Color(0xFFD99F2C)
    /** Where a moon forms. */
    val moon = Color(0xFFC9D6DE)
    val cyan = Color(0xFF67D6F5)
    val blue = Color(0xFF6FA6FF)
    val red = Color(0xFFF2694B)

    /** Behind everything that a tap does something to: what lies on no field is only there to be read. */
    fun field(pressed: Boolean) = if (pressed) line else raised
}

internal val LocalFonts = staticCompositionLocalOf { TheiaFonts(FontFamily.SansSerif, FontFamily.Monospace) }

/** All text in the interface. Numbers inside sans text are set in the fixed-width face. */
@Composable
internal fun Txt(
    text: String,
    modifier: Modifier = Modifier,
    size: TextUnit = 13.sp,
    color: Color = Ink.text,
    weight: FontWeight = FontWeight.Normal,
    mono: Boolean = false,
    maxLines: Int = Int.MAX_VALUE,
    align: TextAlign = TextAlign.Start,
    /** For text straight on the picture. */
    shadow: Boolean = false,
    line: TextUnit = TextUnit.Unspecified,
) {
    val fonts = LocalFonts.current
    val styled = remember(text, mono, fonts, size) {
        AnnotatedString.Builder(text).apply {
            if (!mono) for (r in numberRanges(text)) addStyle(SpanStyle(fontFamily = fonts.mono), r.first, r.last + 1)
            // The Earth symbol comes from a fallback font, where it is drawn oversized.
            for (i in text.indices) if (text[i] == '⊕') addStyle(SpanStyle(fontSize = size * 0.7f), i, i + 1)
        }.toAnnotatedString()
    }
    BasicText(
        text = styled,
        modifier = modifier,
        style = TextStyle(
            color = color,
            fontSize = size,
            lineHeight = line,
            fontWeight = weight,
            fontFamily = if (mono) fonts.mono else fonts.sans,
            textAlign = align,
            shadow = if (shadow) Shadow(Color.Black, blurRadius = 6f) else null,
        ),
        maxLines = maxLines,
        overflow = TextOverflow.Ellipsis,
    )
}
