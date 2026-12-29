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

    // The edits of a scene, see core/motion.h. All but the first are about the chosen body.
    bool add(ImpactParams& p, BodyType type);
    bool remove(ImpactParams& p);
    // Whatever masses a slider has been through, only the last one counts: back where it began all is as it was.
    Vec3d weigh(ImpactParams& p, float mass);
    void setWay(ImpactParams& p, Way way);
    // What each body does, as the last edit left it. Where something else has changed the scene: as places and speeds tell.
    std::vector<Motion> motions(const ImpactParams& p) const { return p.bodies == told_.bodies ? told_.motions : motionsOf(moversOf(p)); }

private:
    struct Told { std::vector<PlacedBody> bodies; std::vector<Motion> motions; };

    // An edit, `how`, is given what each body did and changes that. It is kept, for places and speeds alone do not tell all of it.
    template <class How>
    auto edit(ImpactParams& p, std::vector<Motion> now, How&& how) {
        auto out = how(now);
        told_ = {p.bodies, std::move(now)};
        weighed_ = -1;
        return out;
    }
    // One of many edits by a finger or a slider: each starts from the scene as it was before the first of them.
    void begin(const ImpactParams& p) { told_ = {p.bodies, motions(p)}, before_ = told_, shift_ = {}, weighed_ = -1; }
    template <class How>
    Vec3d again(ImpactParams& p, How&& how) {
        told_ = before_;
        p.bodies = told_.bodies;
        const Vec3d shift = how(told_.motions);
        told_.bodies = p.bodies;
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
    Told told_;            // what the last edit left
    Told before_;          // what was there before a finger or a slider came,
    Vec3d shift_;          // and how far all has gone with the origin since then
    int weighed_ = -1;     // the body whose slider that is, for as long as nothing else is changed
};

}  // namespace theia
