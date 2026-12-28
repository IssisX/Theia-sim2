package com.issisx.theia.engine

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.colorspace.ColorSpaces
import com.issisx.theia.model.BodyType
import com.issisx.theia.model.ImpactParams
import com.issisx.theia.model.ViewMode
import com.issisx.theia.ui.LegendBand
import com.issisx.theia.ui.MPH_PER_KMS
import com.issisx.theia.ui.speedText

/** The color scales of the renderer, sampled from the renderer itself. */
internal object Legends {
    // Ends of the native color ramps (render_types.h).
    private const val RAMP_KELVIN = 16_000f
    private const val RAMP_KMS = 1.6f * 7.9098f

    private val usual = ViewMode.entries.associateWith { mode -> lazy { build(mode, small = false) } }
    private val forSmall = ViewMode.entries.associateWith { mode -> lazy { build(mode, small = true) } }

    /** [topSpeedKms] is where the colors for speed end in a scene, which goes by its own fastest meeting. */
    fun of(mode: ViewMode, params: ImpactParams, topSpeedKms: Float): List<LegendBand> = when {
        !params.scene -> (if (params.small) forSmall else usual).getValue(mode).value
        mode == ViewMode.VELOCITY -> listOf(LegendBand("Speed", scale(mode, 1f, iron = false), listOf("0", speedText(topSpeedKms))))
        mode == ViewMode.MATERIAL -> listOf(LegendBand("Layer", key(mode, 4).take(if (params.bodies.count { it.type != BodyType.HOLE } > 1) 4 else 2), layers(params)))
        params.stars -> gas.value
        else -> usual.getValue(mode).value
    }

    private val gas = lazy {
        listOf(LegendBand("Gas temperature", List(SAMPLES) { Color(NativeEngine.legendColor(ViewMode.entries.size, it / (SAMPLES - 1f), false)) }, listOf("1,000 K", "1 million K")))
    }

    /** What the four colors stand for: outside and core of one, and of the other. */
    private fun layers(params: ImpactParams): List<String> {
        val name = if (params.stars) "Star" else "Planet"
        val (outside, inside) = if (params.stars) "outside" to "core" else "rock" to "iron"
        if (params.bodies.count { it.type != BodyType.HOLE } < 2) return listOf("$name, $outside", "$name, $inside")
        return listOf("$name 1, $outside", "$name 1, $inside", "$name 2, $outside", "$name 2, $inside")
    }

    private fun build(mode: ViewMode, small: Boolean): List<LegendBand> = when (mode) {
        ViewMode.THERMAL -> {
            // Everything hotter is white as well.
            val labels = listOf("0 K", "3,000", "6,000", "9,000 K+")
            listOf(
                LegendBand("Rock temperature", scale(mode, 9_000f / RAMP_KELVIN, iron = false), labels),
                LegendBand("Iron temperature", scale(mode, 9_000f / RAMP_KELVIN, iron = true), labels),
            )
        }
        ViewMode.VELOCITY -> listOf(
            // The unit of small worlds is 500 miles long instead of an Earth radius of 3,959, and their speeds go with it.
            if (small) LegendBand("Speed", scale(mode, 3_000f * 3_959 / 500 / MPH_PER_KMS / RAMP_KMS, iron = false), listOf("0", "1,000", "2,000", "3,000 mph"))
            else LegendBand("Speed", scale(mode, 27_000f / MPH_PER_KMS / RAMP_KMS, iron = false), listOf("0", "9,000", "18,000", "27,000 mph")),
        )
        ViewMode.MATERIAL -> {
            val (one, other) = if (small) "Big" to "Little" else "Earth" to "Theia"
            listOf(LegendBand("Layer", key(mode, 4), listOf("$one rock", "$one iron", "$other rock", "$other iron")))
        }
        ViewMode.PHASE -> listOf(
            LegendBand("Phase", key(mode, 5), listOf("Solid", "Liquid", "Boiling", "Vapor", "Supercritical")),
            // The renderer darkens every phase color to 62 % at 300 K.
            LegendBand("Brightness", listOf(gray(0.62f), gray(1f)), listOf("300 K", "9,000 K")),
        )
    }

    private fun scale(mode: ViewMode, end: Float, iron: Boolean): List<Color> =
        List(SAMPLES) { Color(NativeEngine.legendColor(mode.ordinal, end * it / (SAMPLES - 1), iron)) }

    private fun key(mode: ViewMode, count: Int): List<Color> =
        List(count) { Color(NativeEngine.legendColor(mode.ordinal, (it + 0.5f) / count, false)) }

    /** [light] is linear, as in the shader. */
    private fun gray(light: Float) = Color(red = light, green = light, blue = light, colorSpace = ColorSpaces.LinearSrgb)

    private const val SAMPLES = 32
}
