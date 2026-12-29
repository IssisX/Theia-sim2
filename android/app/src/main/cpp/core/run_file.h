// A saved run on storage: everything it takes to show it again and to let it go on.
//
// A run that was read keeps its moments in the file, where they are fetched as they are shown. So even
// one of several gigabytes opens at once and takes no room twice.
#pragma once
#include <atomic>
#include <string>
#include <vector>

#include "core/blasts.h"
#include "core/recorder.h"
#include "core/scenario.h"

namespace theia {

struct SavedRun {
    ImpactParams params;              // particleCount: what it really ran with, never 0
    double baseEnergy = 0, energyScale = 1, angularScale = 1, shockScale = 1;
    Vec3d baseAngular;
    double branchedAtHours = -1;
    double interval = 0;              // code time between moments
    double playhead = -1;             // the shown moment of a replay, -1 = the end of the run
    double turned[2] = {};            // how far each planet had turned when the run began: its crust is laid on from there
    double boiled = 0;                // and for how long the gas of its stars had boiled, in code time
    std::vector<ImpactEvent> bookmarks;
    std::vector<Blast> blasts;
    std::vector<uint32_t> materials;  // per particle
    std::vector<Snapshot> moments;    // in order, all of them analyzed; none = there is no run
};

// The order is shared with Kotlin.
enum class RunFile : uint8_t { Ok, NoRoom, Unreadable, Failed };

// Returns when everything is safely on storage. The file takes at most half of what is free there, and never
// more than `most` bytes: a longer recording keeps fewer moments, evenly spread, and the marked ones as long as
// they fit. Leaves no file behind when it fails. `progress` goes from 0 to 1.
RunFile writeRun(const std::string& path, SavedRun run, std::atomic<float>& progress, uint64_t most = UINT64_MAX);
// The file may be deleted while the run is in use.
RunFile readRun(const std::string& path, SavedRun& run);

}  // namespace theia
