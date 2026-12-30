package com.issisx.theia.model

/** Everything the interface shows, except the playhead, which moves every frame. */
data class SimUiState(
    val telemetry: Telemetry = Telemetry(),
    val params: ImpactParams = ImpactParams(),
    /** The last settings of each kind that are none of the ready-made ones, to go back to. */
    val own: Map<Kind, ImpactParams> = emptyMap(),
    /** What was set up last of each kind. */
    val last: Map<Kind, ImpactParams> = emptyMap(),
    /** The scene is open in the sandbox, whatever is in it: see [kind]. */
    val sandbox: Boolean = false,
    /** Of each body of the scene. While the engine has not worked it out they are none, or those of the scene before. */
    val parts: List<Part> = emptyList(),
    /** The body of the scene that is chosen in the sandbox, -1 = none. */
    val chosen: Int = -1,
    /** How often a finger there has tapped the picture beside all bodies. */
    val taps: Int = 0,
    /** What the box "Real rock" was set to by hand. A ready-made crash that needs real rock ticks it for itself only. */
    val ownRock: Boolean = false,
    val preview: ApproachPreview = ApproachPreview(),
    /** Earth first, then by mass. */
    val bodies: List<Body> = emptyList(),
    val trackedId: Int = 0,
    val bookmarks: List<Bookmark> = emptyList(),
    /** Shock-heating power over the recording, evenly spaced from 0 to endHours, each 0..1. */
    val shockCurve: List<Float> = emptyList(),
    val viewMode: ViewMode = ViewMode.THERMAL,
    val overlays: Set<Overlay> = setOf(Overlay.LABELS, Overlay.TRAILS, Overlay.SHOCKS),
    /** How particles are drawn: 0 = hard solid balls, 1 = a soft glowing fluid. */
    val softness: Float = DEFAULT_SOFTNESS,
    /** The same among stars, where 0 is glowing gas that throws single sharp sparks and 1 is clouds. */
    val gasSoftness: Float = DEFAULT_SOFTNESS,
    /** Planets are closed worlds with mountains and lava, until something breaks them. Else they are the balls they consist of. */
    val realPlanets: Boolean = true,
    /** One sun that stands still, with day and night, shadows, and air around the planets. Else it follows the viewer. */
    val sunlight: Boolean = true,
    /** The balls close into one liquid surface. Softness fades it into the glow, so at 1 nothing is left of it. */
    val liquidSkin: Boolean = false,
    /** Everything above the plane of the orbits is left out, which shows the bodies from the inside. */
    val cutOpen: Boolean = false,
    /** Shock fronts shine through the rock on their way through a planet. */
    val shockInside: Boolean = true,
    /** Rock that falls back burns on its way down and lands as a fireball. */
    val debrisRain: Boolean = true,
    /** Rock hot enough to boil is a glowing cloud. Else its particles are balls like all others. */
    val vaporCloud: Boolean = true,
    val magmaOcean: Boolean = true,
    val fullSharpness: Boolean = false,
    val camera: CameraSnap = CameraSnap.AUTO,
    val aiming: Boolean = false,
    val aimTool: AimTool = AimTool.PULL,
    val aimPlane: AimPlane = AimPlane.ORBITAL,
    val sound: Boolean = true,
    val haptics: Boolean = true,
    val experiments: List<Experiment> = emptyList(),
    val lab: LabState = LabState(),
    /** Out of sight a run pauses at every multiple of so many simulated hours and the phone says so; 0 = never. */
    val pauseEvery: Int = DEFAULT_PAUSE,
    /** A run out of sight waits for the charger, because the battery is low. */
    val waiting: Boolean = false,
    /** The saved run that is on screen, until it goes on or gives way to something else. */
    val currentExperimentId: Long? = null,
    /** The app has opened the run on screen by itself, because it was there when the app ended, and nothing has happened to it since. */
    val reopened: Boolean = false,
    /** While this is set, no other run can be saved or loaded. */
    val filing: Filing? = null,
    val album: AlbumState = AlbumState(),
    /** Why the last save or load failed, for a few seconds. */
    val fileProblem: String? = null,
    /** Set when the GPU cannot run the simulator; the interface shows it instead of the viewport. */
    val fatalError: String? = null,
) {
    /** The one of the scene on screen. Each kind keeps its own: what makes a planet pretty makes fog of a star. */
    val fuzziness: Float get() = if (params.stars) gasSoftness else softness

    companion object {
        const val DEFAULT_SOFTNESS = 0f
        const val DEFAULT_PAUSE = 48
        val PAUSE_CHOICES = listOf(24, 48, 0)
    }
}

/** Everything the interface can do. */
interface SimActions {
    /** Before launch: updates the staged bodies and the approach at once. */
    fun setParams(params: ImpactParams)
    /** The same, and from now on in the sandbox or not. There a finger on the picture chooses the bodies, moves and throws them. */
    fun setUp(params: ImpactParams, sandbox: Boolean)
    /** Chooses a body of the scene in the sandbox, or none with -1. The next four are about that one, or make another the chosen one. */
    fun choose(body: Int)
    fun addBody(type: BodyType)
    fun removeBody()
    /** In Earths for a planet, else in Suns. */
    fun setBodyMass(mass: Float)
    fun setBodyWay(way: Way)
    fun start()
    fun pause()
    fun resume()
    /** Back to t = 0 with the current parameters. */
    fun reset()

    /** Shows the recorded moment nearest to `hours` and parks there. */
    fun scrubTo(hours: Double)
    /** Replays from the shown moment. Negative speeds run backward. */
    fun replay(speed: Float)
    fun stopReplay()
    /** Leaves the replay for the present moment. A run that the replay has stopped goes on. */
    fun goLive()
    /** Restarts live physics from the shown moment; the recording after it is discarded. */
    fun branchHere()
    /** Pace of live physics, 1 = normal. Anything the phone cannot reach runs as fast as it goes. */
    fun setSpeed(speed: Float)
    /** One of [SimUiState.PAUSE_CHOICES]. */
    fun setPauseEvery(hours: Int)

    fun setViewMode(mode: ViewMode)
    fun setOverlay(overlay: Overlay, on: Boolean)
    /** Of the kind of scene on screen: 0 = hard and sharp .. 1 = soft glow; takes effect at once, in every mode. */
    fun setSoftness(softness: Float)
    fun setLiquidSkin(on: Boolean)
    fun setCutOpen(on: Boolean)
    fun setRealPlanets(on: Boolean)
    fun setSunlight(on: Boolean)
    fun setShockInside(on: Boolean)
    fun setDebrisRain(on: Boolean)
    fun setVaporCloud(on: Boolean)
    fun setMagmaOcean(on: Boolean)
    fun setFullSharpness(on: Boolean)
    /** Calculates sharper shocks from now on, in a run on its way too. Not while the lab runs, which has an engine of its own. */
    fun setShockEngine(on: Boolean)
    fun snapCamera(snap: CameraSnap)
    /** Follows one body with the camera; 0 stops following. */
    fun track(bodyId: Int)

    fun setAiming(on: Boolean)
    fun setAimTool(tool: AimTool)
    fun setAimPlane(plane: AimPlane)

    fun setSound(on: Boolean)
    fun setHaptics(on: Boolean)

    /** Puts what the app has noted about itself on the clipboard: speed, heat, how it was left and why it ended. */
    fun copyReport()

    /** Keeps the report and pictures of the screen in one file. Switched on, it asks for the place first. */
    fun setAlbum(on: Boolean)

    /** Pauses the run and keeps all of it. */
    fun saveExperiment(name: String)
    /** Brings a saved run back as it was left, paused; one without a file only sets up its start. */
    fun loadExperiment(id: Long)
    fun renameExperiment(id: Long, name: String)
    fun deleteExperiment(id: Long)

    /** Runs crash after crash with the present settings until told to stop. Needs the charger, or the user's word. */
    /** Marks a square of the map for START, or takes its mark away. Not while the lab runs. */
    fun markLabCell(cell: LabCell)
    fun startLab(withoutCharger: Boolean)
    /** Stops the lab and brings back the settings from before it. */
    fun stopLab()
    /** Back to t = 0 with the settings of a crash of the lab, but the user's own particle count. */
    fun openLabCell(cell: LabCell)

    /** What panels cover, so the scene centers in the rest and its labels stay readable. */
    fun setCovered(area: Covered)
}

/**
 * Pixels of the picture under panels: along each edge, how far the one in the top left corner reaches, and where the names
 * in the top right corner begin and end.
 */
data class Covered(
    val left: Int = 0,
    val top: Int = 0,
    val right: Int = 0,
    val bottom: Int = 0,
    val cornerRight: Int = 0,
    val cornerBottom: Int = 0,
    val namesLeft: Int = 0,
    val namesBottom: Int = 0,
)

/** The file with the report and pictures of the screen that the app keeps up to date where the user wants it. */
data class AlbumState(
    val on: Boolean = false,
    /** When it was last written, by the clock on the wall; null before the first time. */
    val saved: String? = null,
    /** It cannot be written, for example because it was deleted. */
    val lost: Boolean = false,
)

/** How the window is laid out. */
sealed interface Posture {
    /** Narrow portrait: the cover screen. */
    data object Cover : Posture
    /** The unfolded main screen, near square. */
    data object Unfolded : Posture
    /** Half folded on a table; the hinge separates the picture from the controls. Values in pixels. */
    data class Tabletop(val hingeTop: Int, val hingeBottom: Int) : Posture
}
