package com.issisx.theia

import android.content.pm.ActivityInfo
import android.graphics.Color
import android.os.Bundle
import android.util.Log
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.viewModels
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.text.font.Font
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.viewinterop.AndroidView
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.repeatOnLifecycle
import androidx.window.layout.FoldingFeature
import androidx.window.layout.WindowInfoTracker
import com.issisx.theia.engine.Legends
import com.issisx.theia.engine.SimSurface
import com.issisx.theia.engine.SimViewModel
import com.issisx.theia.engine.fastestHz
import com.issisx.theia.model.Posture
import com.issisx.theia.model.RunMode
import com.issisx.theia.ui.SimulatorScreen
import com.issisx.theia.ui.TheiaFonts
import com.issisx.theia.ui.isOpenShape

private val FONTS = TheiaFonts(
    sans = FontFamily(
        Font(R.font.plex_sans_400, FontWeight.Normal),
        Font(R.font.plex_sans_500, FontWeight.Medium),
        Font(R.font.plex_sans_600, FontWeight.SemiBold),
    ),
    mono = FontFamily(
        Font(R.font.plex_mono_400, FontWeight.Normal),
        Font(R.font.plex_mono_500, FontWeight.Medium),
        Font(R.font.plex_mono_600, FontWeight.SemiBold),
    ),
)

class MainActivity : ComponentActivity() {
    private val model: SimViewModel by viewModels()

    override fun onCreate(savedInstanceState: Bundle?) {
        val bars = SystemBarStyle.dark(Color.TRANSPARENT)
        enableEdgeToEdge(bars, bars)
        window.isNavigationBarContrastEnforced = false
        super.onCreate(savedInstanceState)
        setContent {
            LaunchedEffect(Unit) {
                repeatOnLifecycle(Lifecycle.State.STARTED) { model.follow { display?.fastestHz() ?: 60f } }
            }
            val state by model.state.collectAsStateWithLifecycle()
            val posture = posture()
            LaunchedEffect(posture) { Log.i("theia", "layout: $posture") }
            val view = LocalView.current
            SideEffect {
                view.keepScreenOn = state.telemetry.mode == RunMode.RUNNING || state.telemetry.playing
                // The cover layout is made for portrait; the open one turns freely.
                requestedOrientation = if (posture is Posture.Cover) ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
                else ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED
            }
            SimulatorScreen(
                state = state,
                actions = model,
                posture = posture,
                fonts = FONTS,
                safeArea = WindowInsets.safeDrawing.asPaddingValues(),
                playhead = { model.playhead },
                legend = Legends::of,
                back = { enabled, onBack -> BackHandler(enabled, onBack) },
            ) { modifier, onTap -> AndroidView({ SimSurface(it, model) }, modifier, update = { it.onTap = onTap }) }
        }
    }

    @Composable
    private fun posture(): Posture {
        val layout by remember { WindowInfoTracker.getOrCreate(this).windowLayoutInfo(this) }.collectAsState(null)
        val hinge = layout?.displayFeatures?.filterIsInstance<FoldingFeature>()?.firstOrNull {
            it.state == FoldingFeature.State.HALF_OPENED && it.orientation == FoldingFeature.Orientation.HORIZONTAL
        }
        if (hinge != null) return Posture.Tabletop(hinge.bounds.top, hinge.bounds.bottom)
        val window = LocalWindowInfo.current.containerSize
        val open = isOpenShape(window.width, window.height, LocalDensity.current.density)
        return if (open) Posture.Unfolded else Posture.Cover
    }
}
