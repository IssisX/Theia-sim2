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

    // The edits of a scene, see core/motion.h. All but the first are about the chosen body.
    bool add(ImpactParams& p, BodyType type);
    bool remove(ImpactParams& p);
    // Whatever masses a slider has been through, only the last one counts: back where it began all is as it was.
    Vec3d weigh(ImpactParams& p, float mass);
    void setWay(ImpactParams& p, Way way);
    // What each body does, as the last edit left it. Where something else has changed the scene: as places and speeds tell.
    std::vector<Motion> motions(const ImpactParams& p) const { return p.bodies == told_.bodies ? told_.motions : motionsOf(moversOf(p)); }

private:
    // An edit, `how`, is given what each body did and changes that. It is kept, for places and speeds alone do not tell all of it.
    template <class How>
    auto edit(ImpactParams& p, std::vector<Motion> now, How&& how) {
        auto out = how(now);
        told_ = {p.bodies, std::move(now)};
        weighed_.body = -1;
        return out;
    }

    enum class Held : uint8_t { Nothing, Body, Arrow };
    // Between the rim of a body and the root of its arrow lies some air. A body too small to be seen gets a rim as well.
    struct Root { Vec3d pos; double gap = 0, each = 0; };  // `each`: length for the speed of a circle
    static std::optional<Root> rootOf(const CameraMatrices& m, float pxPerDp, const Mover& body, double distance);

    Held held_ = Held::Nothing;
    int under_ = -1;  // the body where the finger came down
    Vec3d offset_;    // from the finger to what it holds
    double level_ = 0;             // height of the plane that it moves in, and
    std::vector<Motion> before_;   // what the bodies did before
    struct Told { std::vector<PlacedBody> bodies; std::vector<Motion> motions; } told_;
    // The scene before the mass of this body was changed for the first time, for as long as nothing else is.
    struct { int body = -1; Told before; Vec3d shift; } weighed_;
};

}  // namespace theia
