// The scene builder: the bodies of a scene under a finger, before the start. One of them is chosen, and each can be moved
// and thrown. All of it works on the settings of the scene, with where its bodies are seen.
#pragma once
#include <optional>
#include <utility>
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
    // It moves on. How far all went with that, for a scene stays around its center of mass; nothing if nothing changed. Wherever
    // the finger has been with a body, only where it is now counts.
    std::optional<Vec3d> move(const CameraMatrices& m, float pxPerDp, ImpactParams& p, float x, float y);
    // It leaves. One that pressed what it was on, without moving it, chooses that.
    void up(bool pressed, bool tapped);
    void letGo() { held_ = Held::Nothing, under_ = -1; }
    bool pulls() const { return held_ == Held::Arrow; }

    std::optional<Arrow> arrow(const CameraMatrices& m, float pxPerDp, const ImpactParams& p) const;

    // A slider makes the chosen body heavier or lighter. Whatever masses it has been through, only the last one counts: back where
    // it began all is as it was.
    Vec3d weigh(ImpactParams& p, float mass);

private:
    // One of many edits by a finger or a slider: each starts from the scene as it was before the first of them.
    void begin(const ImpactParams& p) { before_ = p.bodies, shift_ = {}, weighed_ = -1; }
    template <class How>
    Vec3d again(ImpactParams& p, How&& how) {
        p.bodies = before_;
        const Vec3d shift = how();
        left_ = p.bodies;
        return shift - std::exchange(shift_, shift);
    }

    enum class Held : uint8_t { Nothing, Body, Arrow };
    // Between the rim of a body and the root of its arrow lies some air. A body too small to be seen gets a rim as well.
    struct Root { Vec3d pos; double gap = 0, each = 0; };  // `each`: length for the speed of a circle
    static std::optional<Root> rootOf(const CameraMatrices& m, float pxPerDp, const Mover& body, double distance);

    Held held_ = Held::Nothing;
    int under_ = -1;       // the body where the finger came down,
    bool moved_ = false;   // whether it has gone anywhere with that yet,
    Vec3d place_;          // and where the body was before
    Vec3d offset_;         // from the finger to what it holds
    double level_ = 0;     // height of the plane that the tip of an arrow moves in
    std::vector<PlacedBody> before_, left_;  // the scene before a finger or a slider came, and as its last step left it,
    Vec3d shift_;                            // and how far all has gone with the origin in between
    int weighed_ = -1;                       // the body whose slider that was
};

}  // namespace theia
