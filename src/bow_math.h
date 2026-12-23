#pragma once

#include "gate_math.h"

namespace watergate {

// The mist bow is an art-directed, camera-facing light overlay rather than a
// view-dependent scattering simulation. Its small arc stays inside the water
// arch; brightness is deliberately independent of sun azimuth and camera yaw.
constexpr double kBowRadiusPerArc = 0.78;
constexpr float kBowTextureOuterRadius = 0.92f;

// The PSS EMISSIVE keyframe table covers 0..500. The plugin writes the final
// emissive value for the bow there (see make_bow_pss in the generator).
// 100% now uses the reserved 500-unit ceiling, which was requested after the
// 400 calibration read clearly in clear daytime. Keep in sync with
// BOW_EMISSIVE_KEY in the generator.
constexpr float kBowEmissiveTableMax = 500.0f;
constexpr float kBowPeakEmissive = 500.0f;

// The dynamic bow anchor follows the dense, still-visible crown of the fine
// mist rather than the later large translucent tail. These normalized particle
// ages span the near-peak opacity part of the water_mist alpha curve.
constexpr double kMistCrownFirstAge = 0.43;
constexpr double kMistCrownLastAge = 0.65;

struct BowVisualInput {
    bool tracked = true;
    double strength = 1.0;        // UI slider, 0 = off, 1 = full (default)
    double sun_pitch_deg = 10.0;  // sun elevation above the local horizon
    double arc_height_m = 24.0;
    double mist_presence = 1.0;   // normalized live mist flow, clamped to 0..1
};

struct BowVisual {
    double daylight = 0.0;
    float opacity = 0.0f;   // written to INITIAL_ALPHA
    float emissive = 0.0f;  // written to EMISSIVE
    float radius_m = 0.0f;  // arc radius derived from the gate span/height
    float size_m = 0.0f;    // written to INITIAL_SIZE
};

// Returns normalized mist presence from the actual applied mist emission
// rates. Both trucks at the standard rate give 1; removing mist on both gives
// 0. Extra-dense flow is capped at 1 so it cannot over-expose the calibrated
// daylight rainbow.
double bow_mist_presence(double left_mist_rate, double right_mist_rate,
                         double standard_rate);

struct MistCrownSample {
    bool valid = false;
    Vec3 displacement_m;  // from the emitting nozzle to the crown sample
    double mean_age = 0.0;  // opacity-weighted normalized mist age
};

// Follow the deterministic mean path of the PSS water_mist particles, using
// the same normalized-alpha, drag and gravity curves as the emitter. The
// returned point is the opacity-weighted centroid over
// [kMistCrownFirstAge, kMistCrownLastAge], after the stream has passed its
// apex. Wind therefore moves the crisp mist crown farther downstream as the
// particles' drag increases; individual turbulent jitter is averaged out.
MistCrownSample evaluate_mist_crown(const Vec3& launch_velocity_mps, const Vec3& wind_mps,
                                    double mist_ttl_s);

// Combine the two crowns by their actual mist emission rates. A truck with no
// mist contributes no weight, so the bow follows the remaining plume.
Vec3 combine_mist_crowns(const Vec3& left_crown, const Vec3& right_crown, double left_mist_rate,
                         double right_mist_rate);

// Evaluate the two independent controls of the daytime art bow:
//   opacity  = visibility gate (daylight and live mist presence)
//   emissive = calibrated HDR radiance (strength squared, daylight boost)
// There is intentionally no sun-azimuth, camera-yaw or camera-pitch term.
// The HDR emissive range is what lets the same restrained arc read in clear
// daytime instead of relying on a fragile 0..1 alpha multiplier.
BowVisual evaluate_bow_visual(const BowVisualInput& input);

}  // namespace watergate
