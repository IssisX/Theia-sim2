package com.issisx.theia

import android.Manifest
import android.content.pm.ActivityInfo
import android.content.pm.PackageManager
import android.graphics.Color
import android.os.Bundle
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.BackHandler
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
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
import com.issisx.theia.engine.NativeEngine
import com.issisx.theia.engine.SimSurface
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
    private val app get() = application as TheiaApp
    private val model by lazy { app.model }
    private var asking = false
    private val notifications = registerForActivityResult(ActivityResultContracts.RequestPermission()) { asking = false }
    private val albumPlace = registerForActivityResult(ActivityResultContracts.CreateDocument("application/zip")) {
        asking = false
        model.placeAlbum(it)
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        val bars = SystemBarStyle.dark(Color.TRANSPARENT)
        enableEdgeToEdge(bars, bars)
        window.isNavigationBarContrastEnforced = false
        super.onCreate(savedInstanceState)
        windows++
        // Without a simulator but with something remembered, Android has ended the app since it was left.
        if (app.running == null) model.begin(savedInstanceState?.takeIf { it.containsKey(LEFT) }?.getLong(LEFT))
        setContent {
            LaunchedEffect(Unit) {
                repeatOnLifecycle(Lifecycle.State.STARTED) { model.follow { display?.fastestHz() ?: 60f } }
            }
            LaunchedEffect(Unit) {
                while (true) {
                    model.placeWanted.receive()
                    asking = true
                    albumPlace.launch("Theia Impact 3D.zip")
                }
            }
            val state by model.state.collectAsStateWithLifecycle()
            val posture = posture()
            val underWay = state.telemetry.launchPending || state.telemetry.mode == RunMode.RUNNING
            LaunchedEffect(underWay) { if (underWay) askForNotifications() }
            LaunchedEffect(posture) { NativeEngine.note("layout: $posture") }
            val view = LocalView.current
            SideEffect {
                // The night lab is for a dark phone.
                view.keepScreenOn = (state.telemetry.mode == RunMode.RUNNING || state.telemetry.playing) && state.lab.running == null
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
                legend = { Legends.of(it, state.params, state.preview.topSpeedKms) },
                back = { enabled, onBack -> BackHandler(enabled, onBack) },
            ) { modifier, onTap -> AndroidView({ SimSurface(it, model) }, modifier, update = { it.onTap = onTap }) }
        }
    }

    override fun onResume() {
        super.onResume()
        NativeEngine.note("On the screen")
        model.comeBack()
    }

    override fun onUserLeaveHint() {
        super.onUserLeaveHint()
        // The notification says it too, but not to those who do not allow any.
        if (!asking && model.willGoOn) Toast.makeText(this, "Still simulating. Swipe the app away to end it.", Toast.LENGTH_LONG).show()
    }

    /** Not in onStop: that can come ten seconds after the app has gone, and a service may only start in the first five. */
    override fun onPause() {
        super.onPause()
        NativeEngine.note(if (isFinishing) "The window is closed" else "Left")
        if (isFinishing) closeIfLast() else if (!isChangingConfigurations && model.leave()) RunService.start(this)
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putLong(LEFT, model.left)
    }

    override fun onDestroy() {
        super.onDestroy()
        if (isFinishing) closeIfLast()
        windows--
    }

    /**
     * Leaving keeps the window or at least its place among the recent apps. One that is finishing was swiped away
     * from there. A window still in front hears of it first in onPause, and Android may leave it at that while the
     * recent apps are open. One that had been paused before hears of it in onDestroy only.
     */
    private fun closeIfLast() {
        if (windows == 1) app.close()
    }

    /** Once, with the first run: from then on leaving the app shows how the run is doing. It goes on either way. */
    private fun askForNotifications() {
        val asked = getPreferences(MODE_PRIVATE)
        if (asked.getBoolean(ASKED, false)) return
        asked.edit().putBoolean(ASKED, true).apply()
        if (checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            asking = true
            notifications.launch(Manifest.permission.POST_NOTIFICATIONS)
        }
    }

    private companion object {
        const val ASKED = "asked_for_notifications"
        const val LEFT = "left"
        var windows = 0  // Android may open a new one before it has taken the old one apart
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
