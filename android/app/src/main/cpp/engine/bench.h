// The scene builder: the bodies of a scene under a finger, before the start. One of them is chosen, and each can be moved
// and thrown. All of it works on the settings of the scene, with where its bodies are seen.
#pragma once
#include <optional>
#include <vector>

#include "core/camera.h"
#include "core/motion.h"
#include "core/scenario.h"

namespace theia {

class Bench {
public:
    // How the chosen body goes by its host: the longer the arrow, the faster. A finger pulls at its tip.
    struct Arrow {
        Vec3f from, tip;
        double speed = 0;  // code units
        Way way = Way::ByHand;
    };

    bool open = false;
    int chosen = -1;  // of the bodies of the scene, -1 = none
    int taps = 0;     // on the picture beside all bodies

    // A finger comes down on the picture. Whether it holds a body or the arrow now, or else turns the view.
    bool down(const CameraMatrices& m, float pxPerDp, const ImpactParams& p, float x, float y);
    // It moves on. How far all went with that, for a scene stays around its center of mass; nothing if nothing changed.
    std::optional<Vec3d> move(const CameraMatrices& m, float pxPerDp, ImpactParams& p, float x, float y);
    // It leaves. One that pressed what it was on, without moving it, chooses that.
    void up(bool pressed, bool tapped);
    void letGo() { held_ = Held::Nothing, under_ = -1; }
    bool pulls() const { return held_ == Held::Arrow; }

    std::optional<Arrow> arrow(const CameraMatrices& m, float pxPerDp, const ImpactParams& p) const;

private:
    enum class Held : uint8_t { Nothing, Body, Arrow };
    // Between the rim of a body and the root of its arrow lies some air. A body too small to be seen gets a rim as well.
    struct Root { Vec3d pos; double gap = 0, each = 0; };  // `each`: length for the speed of a circle
    static std::optional<Root> rootOf(const CameraMatrices& m, float pxPerDp, const Mover& body, double distance);

    Held held_ = Held::Nothing;
    int under_ = -1;  // the body where the finger came down
    Vec3d offset_;    // from the finger to what it holds
    double level_ = 0;                // height of the plane that it moves in, and
    std::vector<Motion> motions_;     // what the bodies did before
};

}  // namespace theia
