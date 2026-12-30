package com.issisx.theia.engine

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.colorspace.ColorSpaces
import com.issisx.theia.model.BodyType
import com.issisx.theia.model.SimUiState
import com.issisx.theia.model.ViewMode
import com.issisx.theia.ui.LegendBand
import com.issisx.theia.ui.MPH_PER_KMS
import com.issisx.theia.ui.partName
import com.issisx.theia.ui.speedText

/** The color scales of the renderer, sampled from the renderer itself. */
internal object Legends {
    // Ends of the native color ramps (render_types.h).
    private const val RAMP_KELVIN = 16_000f
    private const val RAMP_KMS = 1.6f * 7.9098f

    private val usual = ViewMode.entries.associateWith { mode -> lazy { build(mode, small = false) } }
    private val forSmall = ViewMode.entries.associateWith { mode -> lazy { build(mode, small = true) } }

    /** The colors for speed end in a scene where its fastest meeting does. */
    fun of(mode: ViewMode, state: SimUiState): List<LegendBand> = when {
        !state.params.scene -> (if (state.params.small) forSmall else usual).getValue(mode).value
        mode == ViewMode.VELOCITY -> listOf(LegendBand("Speed", scale(mode, 1f, iron = false), listOf("0", speedText(state.preview.topSpeedKms))))
        state.params.galaxies -> listOf(if (mode == ViewMode.MATERIAL) origins(state) else starlight.value)
        mode == ViewMode.MATERIAL -> listOf(layers(state))
        state.params.stars -> gas.value
        else -> usual.getValue(mode).value
    }

    private val gas = lazy {
        listOf(LegendBand("Gas temperature", List(SAMPLES) { Color(NativeEngine.legendColor(ViewMode.entries.size, it / (SAMPLES - 1f), false)) }, listOf("1,000 K", "1 million K")))
    }

    private val starlight = lazy { LegendBand("Light", List(LIGHTS.size) { galaxyColor(1, it) }, LIGHTS) }

    /** What came from which galaxy: the renderer keeps four colors of each, the last for what cannot be seen. */
    private fun origins(state: SimUiState): LegendBand {
        val names = state.params.bodies.indices.map { partName(state, it) }
        return LegendBand("Origin", names.indices.flatMap { i -> List(3) { galaxyColor(2, 4 * i + ORDER[it]) } }, names.flatMap { listOf("$it, disc", "$it, middle", "$it, gas") })
    }

    /** Color [i] of a list that comes after those of the views and of the gas of stars: palette.h. */
    private fun galaxyColor(list: Int, i: Int) = Color(NativeEngine.legendColor(ViewMode.entries.size + list, i.toFloat(), false))

    private val LIGHTS = listOf("Old stars", "Like the Sun", "Hot stars", "Newborn", "Glowing gas")
    private val ORDER = listOf(1, 2, 0)

    /** Outside and core of one body or two. If there are more, each has a color of its own, and all their cores have one. */
    private fun layers(state: SimUiState): LegendBand {
        val stars = state.params.stars  // planets beside them have no layers
        val names = state.params.bodies.indices.filter { state.params.bodies[it].type == if (stars) BodyType.STAR else BodyType.PLANET }.map { partName(state, it) }
        val (outside, inside) = if (stars) "outside" to "core" else "rock" to "iron"
        if (names.size <= 2) return LegendBand("Layer", key(ViewMode.MATERIAL, 4).take(2 * names.size), names.flatMap { listOf("$it, $outside", "$it, $inside") })
        val colors = List(2 * names.size) { Color(NativeEngine.legendColor(ViewMode.MATERIAL.ordinal, (it + 0.5f) / 4, false)) }
        return LegendBand("Layer", colors.filterIndexed { i, _ -> i % 2 == 0 } + colors[1], names + if (stars) "Cores" else "Iron cores")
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
