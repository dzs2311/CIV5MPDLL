#pragma once
#include <algorithm>
#include <cmath>
#include <string>

namespace river_placement {

inline float beamScale(float beam, float fallback)
{
    return std::isfinite(beam) && beam > 0 ? (std::min)(1.0f, 16.0f / beam) : fallback;
}

inline float dockYaw(float tangent, int facing, float course)
{
    // Keep the existing river anchor / placement coordinate convention.
    constexpr float pi = 3.14159265358979323846f;
    return facing >= 0 && facing <= 5 && std::cos(course - tangent + pi/2) < 0
        ? tangent + pi : tangent;
}

inline const char* transport(const std::string& row)
{
    if(row == "ART_DEF_UNIT_GALLEY") return "ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEY";
    if(row == "ART_DEF_UNIT_GALLEON") return "ART_DEF_UNIT_SP_RIVER_TRANSPORT_GALLEON";
    if(row == "ART_DEF_UNIT_TRANSPORT") return "ART_DEF_UNIT_SP_RIVER_TRANSPORT_TRANSPORT";
    if(row == "ART_DEF_UNIT_U_POLYNESIAN_WAR_CANOE") return "ART_DEF_UNIT_SP_RIVER_TRANSPORT_WAR_CANOE";
    if(row == "ART_DEF_UNIT_U_DANISH_LONGBOAT") return "ART_DEF_UNIT_SP_RIVER_TRANSPORT_LONGBOAT";
    return nullptr;
}

struct Vec { float x, y, z; };
inline bool finiteVec(Vec p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }

// World-space correction applied once, after the native pose. Capture a fresh
// unmodified root each frame. The pivot is the waterline, not a moving bone.
struct Correction {
    Vec pivot{}, target{};
    float c = 1, s = 0, scale = 1;
    Vec vector(Vec v) const {
        return {scale*(c*v.x-s*v.y), scale*(s*v.x+c*v.y), scale*v.z};
    }
    Vec point(Vec p) const {
        Vec v = vector({p.x-pivot.x, p.y-pivot.y, p.z-pivot.z});
        return {target.x+v.x, target.y+v.y, target.z+v.z};
    }
};

// Only for verified native unit roots. Never infer identity from a nearby
// draw. The caller supplies the interpolated scale and current water height.
struct NativeSample {
    bool matched = false, visible = false, alive = false, boat = false;
    bool fighting = false, walking = false, anchored = false;
    Vec root{}, dock{};
    float yaw = 0, berthYaw = 0, waterZ = 0, scale = 1;
};

// Native transport figures, not meshes or palette slots. Re-evaluate from
// the unmodified native visibility every frame, including after embark/era
// changes. Never restore a casualty or suppress a combat participant.
struct TransportPlan {
    unsigned show;
    bool centerSurvivor;
};
inline TransportPlan nativeTransport(const NativeSample& u, bool embarked,
                                     const std::string& art, unsigned members,
                                     unsigned nativeVisible, bool combatKnown)
{
    if(!combatKnown || u.fighting || !u.matched || !u.visible || !u.alive ||
       !u.boat || !u.anchored || !embarked || members!=2 || nativeVisible>3 ||
       !nativeVisible || !transport(art))
        return {nativeVisible,false};
    return {(nativeVisible & 1u) ? 1u : 2u,true};
}

inline bool nativeCorrection(const NativeSample& u, Correction& out)
{
    out = {};
    if(!u.matched || !u.visible || !u.alive || !u.boat || u.fighting || !u.anchored ||
       !finiteVec(u.root) || !std::isfinite(u.scale) || u.scale <= 0) return false;
    if(u.walking) {
        if(!std::isfinite(u.waterZ)) return false;
        out.target = {u.root.x, u.root.y, u.waterZ};
    } else {
        const float delta = u.berthYaw-u.yaw;
        if(!finiteVec(u.dock) || !std::isfinite(delta)) return false;
        out.target = u.dock;
        out.c = std::cos(delta);
        out.s = std::sin(delta);
    }
    out.pivot = u.root;
    out.scale = u.scale;
    return true;
}
} // namespace river_placement
