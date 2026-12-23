#include "bow_math.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace watergate {

namespace {

constexpr double kBowDaylightFullDeg = 10.0;
constexpr double kBowDaylightOffDeg = 2.5;
constexpr int kMistCrownIntegrationSteps = 360;

struct CurvePoint {
    double age;
    double value;
};

// These are the mean water_mist curves in tools/generate_particles.py /
// water_gate.pss. Keep them in sync if those particle curves are retuned.
// Alpha is only needed through the crown window; drag/gravity are kept whole
// to make the intended correspondence easy to audit.
constexpr std::array<CurvePoint, 14> kMistAlphaCurve{{
    {0.00, 0.000}, {0.30, 0.000}, {0.32, 0.004}, {0.36, 0.015}, {0.40, 0.050},
    {0.43, 0.105}, {0.46, 0.160}, {0.50, 0.200}, {0.58, 0.180}, {0.68, 0.140},
    {0.80, 0.080}, {0.90, 0.035}, {0.97, 0.008}, {1.00, 0.000},
}};
constexpr std::array<CurvePoint, 6> kMistDragCurve{{
    {0.00, 0.16}, {0.43, 0.16}, {0.56, 0.22}, {0.72, 0.42}, {0.75, 0.42}, {1.00, 0.74},
}};
constexpr std::array<CurvePoint, 5> kMistGravityCurve{{
    {0.00, 1.00}, {0.43, 1.00}, {0.56, 0.86}, {0.75, 0.78}, {1.00, 0.90},
}};

double interpolate_curve(const CurvePoint* points, int count, double age) {
    if (age <= points[0].age) return points[0].value;
    for (int i = 1; i < count; ++i) {
        if (age <= points[i].age) {
            const CurvePoint& a = points[i - 1];
            const CurvePoint& b = points[i];
            return a.value + (b.value - a.value) * (age - a.age) / (b.age - a.age);
        }
    }
    return points[count - 1].value;
}

Vec3 acceleration(const Vec3& velocity, const Vec3& wind, double drag_per_s, double gravity_mps2,
                  double gravity_scale) {
    return Vec3{-drag_per_s * (velocity.x - wind.x),
                -drag_per_s * (velocity.y - wind.y) - gravity_mps2 * gravity_scale,
                -drag_per_s * (velocity.z - wind.z)};
}

double smoothstep01(double edge0, double edge1, double value) {
    if (!(edge1 > edge0) || !std::isfinite(value)) return 0.0;
    const double t = std::clamp((value - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

}  // namespace

double bow_mist_presence(double left_mist_rate, double right_mist_rate,
                         double standard_rate) {
    if (!std::isfinite(left_mist_rate) || !std::isfinite(right_mist_rate) ||
        !std::isfinite(standard_rate) || left_mist_rate < 0.0 || right_mist_rate < 0.0 ||
        standard_rate <= 0.0) {
        return 0.0;
    }
    const double average_rate = 0.5 * (left_mist_rate + right_mist_rate);
    return std::clamp(average_rate / standard_rate, 0.0, 1.0);
}

MistCrownSample evaluate_mist_crown(const Vec3& launch_velocity_mps, const Vec3& wind_mps,
                                    double mist_ttl_s) {
    MistCrownSample result;
    if (!(mist_ttl_s > 0.0) || !std::isfinite(mist_ttl_s) ||
        !(launch_velocity_mps.y > 0.0) ||
        !std::isfinite(launch_velocity_mps.x) || !std::isfinite(launch_velocity_mps.y) ||
        !std::isfinite(launch_velocity_mps.z) || !std::isfinite(wind_mps.x) ||
        !std::isfinite(wind_mps.y) || !std::isfinite(wind_mps.z)) {
        return result;
    }

    const double dt = mist_ttl_s * kMistCrownLastAge / kMistCrownIntegrationSteps;
    Vec3 position;
    Vec3 velocity = launch_velocity_mps;
    Vec3 weighted_position;
    double weight_sum = 0.0;
    double weighted_age = 0.0;
    for (int i = 0; i < kMistCrownIntegrationSteps; ++i) {
        const double age_mid =
            (static_cast<double>(i) + 0.5) * kMistCrownLastAge / kMistCrownIntegrationSteps;
        const double drag = interpolate_curve(kMistDragCurve.data(),
                                              static_cast<int>(kMistDragCurve.size()), age_mid);
        const double gravity = interpolate_curve(
            kMistGravityCurve.data(), static_cast<int>(kMistGravityCurve.size()), age_mid);
        const Vec3 a = acceleration(velocity, wind_mps, drag, kNormalGravityMps2, gravity);
        const Vec3 v_mid = velocity + a * (0.5 * dt);
        const Vec3 a_mid = acceleration(v_mid, wind_mps, drag, kNormalGravityMps2, gravity);
        const Vec3 v_next = velocity + a_mid * dt;
        const Vec3 p_mid = position + v_mid * (0.5 * dt);
        position = position + v_mid * dt;
        velocity = v_next;

        if (age_mid >= kMistCrownFirstAge) {
            const double weight = interpolate_curve(kMistAlphaCurve.data(),
                                                    static_cast<int>(kMistAlphaCurve.size()), age_mid);
            weighted_position.x += weight * p_mid.x;
            weighted_position.y += weight * p_mid.y;
            weighted_position.z += weight * p_mid.z;
            weight_sum += weight;
            weighted_age += weight * age_mid;
        }
    }
    if (!(weight_sum > 0.0) || !std::isfinite(weight_sum)) return result;
    result.displacement_m = weighted_position / weight_sum;
    result.mean_age = weighted_age / weight_sum;
    result.valid = std::isfinite(result.displacement_m.x) && std::isfinite(result.displacement_m.y) &&
                   std::isfinite(result.displacement_m.z);
    return result;
}

Vec3 combine_mist_crowns(const Vec3& left_crown, const Vec3& right_crown, double left_mist_rate,
                         double right_mist_rate) {
    if (!std::isfinite(left_crown.x) || !std::isfinite(left_crown.y) ||
        !std::isfinite(left_crown.z) || !std::isfinite(right_crown.x) ||
        !std::isfinite(right_crown.y) || !std::isfinite(right_crown.z)) {
        return Vec3{};
    }
    double left_weight = 0.0;
    double right_weight = 0.0;
    if (std::isfinite(left_mist_rate) && left_mist_rate > 0.0) left_weight = left_mist_rate;
    if (std::isfinite(right_mist_rate) && right_mist_rate > 0.0) right_weight = right_mist_rate;
    const double sum = left_weight + right_weight;
    if (!(sum > 0.0)) {
        return Vec3{0.5 * (left_crown.x + right_crown.x), 0.5 * (left_crown.y + right_crown.y),
                    0.5 * (left_crown.z + right_crown.z)};
    }
    return Vec3{(left_crown.x * left_weight + right_crown.x * right_weight) / sum,
                (left_crown.y * left_weight + right_crown.y * right_weight) / sum,
                (left_crown.z * left_weight + right_crown.z * right_weight) / sum};
}

BowVisual evaluate_bow_visual(const BowVisualInput& input) {
    BowVisual out;
    const double arc_height =
        std::isfinite(input.arc_height_m) ? std::max(0.0, input.arc_height_m) : 0.0;
    const double radius = std::max(4.0, arc_height * kBowRadiusPerArc);
    out.radius_m = static_cast<float>(radius);
    out.size_m = static_cast<float>(2.0 * radius / kBowTextureOuterRadius);

    if (!input.tracked) return out;
    if (!std::isfinite(input.strength) || !std::isfinite(input.sun_pitch_deg) ||
        !std::isfinite(input.mist_presence)) {
        return out;
    }
    const double strength = std::clamp(input.strength, 0.0, 1.0);
    out.daylight = smoothstep01(kBowDaylightOffDeg, kBowDaylightFullDeg, input.sun_pitch_deg);
    const double mist = std::clamp(input.mist_presence, 0.0, 1.0);
    if (strength <= 0.0 || out.daylight <= 0.0 || mist <= 0.0) return out;

    // Visibility and radiance are separate channels. A squared strength curve
    // keeps lower slider positions subtle, while the default 100% top is the
    // calibrated bright-weather setting.
    out.opacity = static_cast<float>(out.daylight * mist);
    const double calibrated_radiance =
        static_cast<double>(kBowPeakEmissive) * strength * strength * out.daylight;
    out.emissive = static_cast<float>(
        std::clamp(calibrated_radiance, 0.0, static_cast<double>(kBowEmissiveTableMax)));
    return out;
}

}  // namespace watergate
