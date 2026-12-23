#include "bow_math.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace {

using namespace watergate;

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::printf("test_bow_math.cpp:%d: CHECK(%s) failed\n", line, expression);
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

bool near(double a, double b, double eps = 1.0e-6) {
    return std::fabs(a - b) <= eps;
}

Vec3 launch_from_aim(const WindAim& base, double elevation_offset_deg) {
    const double elevation = (base.elevation_deg + elevation_offset_deg) * kDegToRad;
    const double heading = base.heading_deg * kDegToRad;
    return Vec3{base.speed_mps * std::cos(elevation) * std::sin(heading),
                base.speed_mps * std::sin(elevation),
                -base.speed_mps * std::cos(elevation) * std::cos(heading)};
}

}  // namespace

int run_bow_math_tests() {
    using namespace watergate;

    // Actual live mist flow: normalized to two standard trucks (150/s each).
    // One mist-free truck halves the presence; both mist-free turns it off.
    // Extra-dense flow is capped so it cannot over-expose the calibrated bow.
    CHECK(near(bow_mist_presence(150.0, 150.0, 150.0), 1.0));
    CHECK(near(bow_mist_presence(0.0, 0.0, 150.0), 0.0));
    CHECK(near(bow_mist_presence(150.0, 0.0, 150.0), 0.5));
    CHECK(near(bow_mist_presence(90.0, 90.0, 150.0), 0.6));
    CHECK(near(bow_mist_presence(300.0, 300.0, 150.0), 1.0));
    CHECK(near(bow_mist_presence(-1.0, 150.0, 150.0), 0.0));
    CHECK(near(bow_mist_presence(std::numeric_limits<double>::quiet_NaN(), 150.0, 150.0),
               0.0));

    BowVisualInput input;
    CHECK(near(input.strength, 1.0));
    input.strength = 1.0;
    input.sun_pitch_deg = 35.0;
    input.arc_height_m = 21.0;
    input.mist_presence = 1.0;
    const BowVisual noon = evaluate_bow_visual(input);

    // Noon, full strength and standard mist reach the calibrated HDR top with
    // full opacity. The arc still keeps its accepted small geometry.
    CHECK(near(noon.daylight, 1.0));
    CHECK(near(noon.opacity, 1.0));
    CHECK(near(noon.emissive, kBowPeakEmissive));
    CHECK(noon.emissive <= kBowEmissiveTableMax);
    const double expected_radius = 21.0 * kBowRadiusPerArc;
    CHECK(near(noon.size_m, 2.0 * expected_radius / kBowTextureOuterRadius, 1.0e-5));
    CHECK(noon.size_m > 30.0f && noon.size_m < 40.0f);

    // The slider is a true radiance control: an intermediate 25% remains a
    // low-end setting, while the default 100% is a distinct daytime setting.
    BowVisualInput quarter = input;
    quarter.strength = 0.25;
    const BowVisual quarter_visible = evaluate_bow_visual(quarter);
    CHECK(quarter_visible.opacity > 0.99f);
    CHECK(quarter_visible.emissive > 0.0f);
    CHECK(quarter_visible.emissive < noon.emissive * 0.1f);
    CHECK(near(quarter_visible.emissive, kBowPeakEmissive * 0.25 * 0.25, 1.0e-4));

    BowVisualInput half = input;
    half.strength = 0.5;
    const BowVisual half_visible = evaluate_bow_visual(half);
    CHECK(half_visible.emissive > quarter_visible.emissive);
    CHECK(half_visible.emissive < noon.emissive);
    CHECK(near(half_visible.emissive, kBowPeakEmissive * 0.25, 1.0e-4));

    BowVisualInput off = input;
    off.strength = 0.0;
    const BowVisual off_visible = evaluate_bow_visual(off);
    CHECK(near(off_visible.opacity, 0.0));
    CHECK(near(off_visible.emissive, 0.0));

    // Mist controls visibility even when the radiance slider is at 100%.
    // This is what stops a colored arc hanging in front of a mist-free gate.
    BowVisualInput no_mist = input;
    no_mist.mist_presence = 0.0;
    const BowVisual no_mist_visible = evaluate_bow_visual(no_mist);
    CHECK(near(no_mist_visible.opacity, 0.0));
    CHECK(near(no_mist_visible.emissive, 0.0));
    BowVisualInput half_mist = input;
    half_mist.mist_presence = 0.5;
    const BowVisual half_mist_visible = evaluate_bow_visual(half_mist);
    CHECK(near(half_mist_visible.opacity, 0.5));
    CHECK(near(half_mist_visible.emissive, noon.emissive));

    // Day/night: invisible below the twilight cut-off, smooth fade through
    // twilight, and strong daytime radiance independent of sun azimuth
    // (evaluate_bow_visual has no azimuth input by design).
    BowVisualInput night = input;
    night.sun_pitch_deg = -20.0;
    const BowVisual night_visible = evaluate_bow_visual(night);
    CHECK(near(night_visible.daylight, 0.0));
    CHECK(near(night_visible.opacity, 0.0));
    CHECK(near(night_visible.emissive, 0.0));
    CHECK(night_visible.size_m > 0.0f);

    BowVisualInput twilight = input;
    twilight.sun_pitch_deg = 6.25;
    const BowVisual twilight_visible = evaluate_bow_visual(twilight);
    CHECK(twilight_visible.daylight > 0.0 && twilight_visible.daylight < 1.0);
    CHECK(twilight_visible.emissive > 0.0f && twilight_visible.emissive < noon.emissive);
    CHECK(twilight_visible.opacity > 0.0f && twilight_visible.opacity < noon.opacity);
    BowVisualInput below = twilight;
    below.sun_pitch_deg = 2.4;
    const BowVisual below_visible = evaluate_bow_visual(below);
    CHECK(near(below_visible.opacity, 0.0));
    CHECK(near(below_visible.emissive, 0.0));

    // The tracking source can be missing at startup or after a renderer
    // failure: fail closed rather than leaving a stale bright bow behind.
    BowVisualInput untracked = input;
    untracked.tracked = false;
    const BowVisual untracked_visible = evaluate_bow_visual(untracked);
    CHECK(near(untracked_visible.opacity, 0.0));
    CHECK(near(untracked_visible.emissive, 0.0));
    CHECK(untracked_visible.size_m > 0.0f);

    // Invalid external values do not leak NaN into instance datarefs.
    BowVisualInput invalid = input;
    invalid.sun_pitch_deg = std::numeric_limits<double>::quiet_NaN();
    const BowVisual invalid_visible = evaluate_bow_visual(invalid);
    CHECK(near(invalid_visible.opacity, 0.0));
    CHECK(near(invalid_visible.emissive, 0.0));

    {
        // Independent default-value check for the new mist follower.
        CHECK(!evaluate_mist_crown(Vec3{20.0, 20.0, 0.0}, Vec3{}, 0.0).valid);
        CHECK(!evaluate_mist_crown(Vec3{20.0, -1.0, 0.0}, Vec3{}, 4.5).valid);
        CHECK(!evaluate_mist_crown(Vec3{20.0, 20.0, 0.0},
                                   Vec3{std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0}, 4.5)
                   .valid);

        // Reproduce the plugin's aiming/trim path for the live span=68,
        // arc=21 setup (nozzles 33.75 m either side of centre, 2.70 m high).
        // A sample of the real PSS mist curves at standard life should lie
        // inside the dense-crown window and average about 0.54 of mist life.
        const auto crowd = [](const Vec3& nozzle, double target_x, double elevation_offset_deg,
                              const Vec3& wind) {
            const WindAim base = drag_apex_aim(
                Vec3{target_x - nozzle.x, 21.0 - nozzle.y, 0.0}, wind, 0.16);
            const Vec3 launch = launch_from_aim(base, elevation_offset_deg);
            const DragApexState apex = drag_apex_state(launch, wind, 0.16);
            const double reference_life = std::clamp(apex.time_s * 1.08 + 0.05, 0.6, 9.8);
            const MistCrownSample sample =
                evaluate_mist_crown(launch, wind, 2.25 * reference_life);
            CHECK(sample.valid);
            CHECK(sample.mean_age >= kMistCrownFirstAge);
            CHECK(sample.mean_age <= kMistCrownLastAge);
            CHECK(near(sample.mean_age, 0.541, 0.01));
            CHECK(std::isfinite(sample.displacement_m.x));
            CHECK(std::isfinite(sample.displacement_m.y));
            CHECK(std::isfinite(sample.displacement_m.z));
            return nozzle + sample.displacement_m;
        };
        const Vec3 left_nozzle{-33.75, 2.70, 0.0};
        const Vec3 right_nozzle{33.75, 2.70, 0.0};
        const Vec3 calm{};
        const Vec3 cross{0.0, 0.0, 8.0};
        const Vec3 tail{16.0, 0.0, 0.0};
        const Vec3 lc = crowd(left_nozzle, 0.0, 3.0, calm);
        const Vec3 rc = crowd(right_nozzle, 0.0, -4.0, calm);
        const Vec3 lx = crowd(left_nozzle, 0.0, 3.0, cross);
        const Vec3 rx = crowd(right_nozzle, 0.0, -4.0, cross);
        const Vec3 lt = crowd(left_nozzle, 0.0, 3.0, tail);
        const Vec3 rt = crowd(right_nozzle, 0.0, -4.0, tail);

        // The +3 degree left trim makes its crown higher and slightly past
        // centre; the -4 degree right trim makes its crown lower and short of
        // centre. This is the two-column position the old fixed anchor ignored.
        CHECK(lc.x > 8.0 && lc.x < 9.0);
        CHECK(rc.x < -9.0 && rc.x > -11.0);
        CHECK(lc.y > 20.0 && rc.y < 17.0);
        CHECK(lc.y > rc.y + 3.0);
        const Vec3 calm_mid = combine_mist_crowns(lc, rc, 150.0, 150.0);
        CHECK(near(calm_mid.x, -0.688, 0.01));
        CHECK(near(calm_mid.y, 18.558, 0.01));
        CHECK(near(calm_mid.z, 0.0, 1.0e-9));
        // The old billboard centre was at the ground, so its visible crest was
        // only R = .78 * arc. The followed crown is clearly higher than that.
        CHECK(calm_mid.y > 21.0 * kBowRadiusPerArc + 1.5);

        // A side wind moves both dense crowns downwind. At 8 m/s the combined
        // anchor follows by roughly a metre, while the crosswind does not
        // spuriously lift/lower the mean crown when trims are symmetric.
        const Vec3 cross_mid = combine_mist_crowns(lx, rx, 150.0, 150.0);
        CHECK(cross_mid.z > 0.8);
        CHECK(lx.z > 1.0 && rx.z > 0.4);
        CHECK(near(cross_mid.x, calm_mid.x, 0.02));
        CHECK(near(cross_mid.y, calm_mid.y, 0.02));
        const Vec3 calm_symmetric = combine_mist_crowns(
            crowd(left_nozzle, 0.0, 0.0, calm), crowd(right_nozzle, 0.0, 0.0, calm), 150.0,
            150.0);
        CHECK(near(calm_symmetric.x, 0.0, 1.0e-9));
        CHECK(near(calm_symmetric.z, 0.0, 1.0e-9));
        CHECK(calm_symmetric.y > 18.5);
        const Vec3 cross_opposite = combine_mist_crowns(
            crowd(left_nozzle, 0.0, 3.0, Vec3{0.0, 0.0, -8.0}),
            crowd(right_nozzle, 0.0, -4.0, Vec3{0.0, 0.0, -8.0}), 150.0, 150.0);
        CHECK(near(cross_opposite.z, -cross_mid.z, 0.02));

        // A strong wind along the gate axis changes both where each trimmed
        // plume's crown lands and the combined anchor (about 1.9 m here).
        const Vec3 tail_mid = combine_mist_crowns(lt, rt, 150.0, 150.0);
        CHECK(tail_mid.x > calm_mid.x + 1.5);
        CHECK(near(tail_mid.y, 18.346, 0.03));
        CHECK(near(tail_mid.z, 0.0, 1.0e-9));

        // Actual flow weighting: no mist on one side follows the remaining
        // plume; equal standard rates recover the midpoint.
        const Vec3 left_only = combine_mist_crowns(lc, rc, 150.0, 0.0);
        CHECK(near(left_only.x, lc.x, 1.0e-9));
        CHECK(near(left_only.y, lc.y, 1.0e-9));
        const Vec3 right_only = combine_mist_crowns(lc, rc, 0.0, 150.0);
        CHECK(near(right_only.x, rc.x, 1.0e-9));
        CHECK(near(right_only.y, rc.y, 1.0e-9));
        const Vec3 weighted = combine_mist_crowns(lc, rc, 300.0, 150.0);
        CHECK(near(weighted.x, (2.0 * lc.x + rc.x) / 3.0, 1.0e-9));
        CHECK(near(weighted.y, (2.0 * lc.y + rc.y) / 3.0, 1.0e-9));
        const Vec3 no_flow = combine_mist_crowns(lc, rc, 0.0, 0.0);
        CHECK(near(no_flow.x, 0.5 * (lc.x + rc.x), 1.0e-9));
        CHECK(near(no_flow.y, 0.5 * (lc.y + rc.y), 1.0e-9));
    }

    return g_failures;
}
