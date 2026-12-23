#pragma once

#include <cmath>

namespace watergate {

constexpr double kPi = 3.141592653589793238462643383279502884;
constexpr double kDegToRad = kPi / 180.0;
constexpr double kNormalGravityMps2 = 9.80665;

struct Vec2 {
    double x = 0.0;  // local east, metres
    double z = 0.0;  // local south, metres
};

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

inline Vec3 operator+(const Vec3& a, const Vec3& b) {
    return Vec3{a.x + b.x, a.y + b.y, a.z + b.z};
}
inline Vec3 operator-(const Vec3& a, const Vec3& b) {
    return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}
inline Vec3 operator*(const Vec3& v, double s) {
    return Vec3{v.x * s, v.y * s, v.z * s};
}
inline Vec3 operator*(double s, const Vec3& v) {
    return v * s;
}
inline Vec3 operator/(const Vec3& v, double s) {
    return Vec3{v.x / s, v.y / s, v.z / s};
}

double normalize_heading(double heading_deg);
Vec2 heading_vector(double heading_deg);

struct GateLayout {
    Vec2 left;
    Vec2 right;
    double left_heading_deg = 0.0;
    double right_heading_deg = 0.0;
};

// A gate heading is the true heading of the left-to-right axis: 90 degrees is
// east-west with the left truck to the west. Trucks face the gate centre.
GateLayout compute_gate_layout(Vec2 centre, double gate_heading_deg, double span_m);

struct BallisticAim {
    double elevation_deg = 0.0;
    double speed_mps = 0.0;
};

// Solve the symmetric, no-drag projectile that peaks above the midpoint of a
// span. d is the horizontal nozzle-to-apex distance, h is the apex height above
// the nozzle. Nozzle and apex are at the same horizontal plane for this model.
BallisticAim ballistic_aim(double horizontal_distance_m, double apex_height_above_nozzle_m,
                           double gravity_mps2 = kNormalGravityMps2);

struct WindAim {
    double speed_mps = 0.0;
    double elevation_deg = 0.0;
    double heading_deg = 0.0;
    double time_to_apex_s = 0.0;
    Vec3 launch_velocity_mps;
    Vec3 apex_velocity_mps;
};

struct DragApexState {
    double time_s = 0.0;
    Vec3 displacement;
    Vec3 velocity;
};

// Aim a water jet whose particles experience linear aerodynamic drag toward
// the local air velocity (wind.x/y/z, metres per second in local east/up/south
// axes). displacement_to_apex is measured from the nozzle to the requested
// highest point. The returned launch velocity has zero vertical speed at that
// point and accounts for the downwind displacement caused by drag.
//
// For drag_per_s == 0 this reduces to an ordinary ballistic arc. Invalid
// geometry or wind that makes the target unreachable returns a zero-speed aim.
WindAim drag_apex_aim(const Vec3& displacement_to_apex, const Vec3& wind,
                      double drag_per_s, double gravity_mps2 = kNormalGravityMps2);

// Evaluate the apex (vertical speed first reaches zero) for a free launch
// velocity under the same linear-drag model. Used when the user trims one
// truck's launch speed/elevation away from the automatic aim. Returns a zero
// time when the trajectory has no upward apex.
DragApexState drag_apex_state(const Vec3& launch_velocity, const Vec3& wind,
                              double drag_per_s, double gravity_mps2 = kNormalGravityMps2);

struct TopDownView {
    double target_x = 0.0;
    double target_z = 0.0;
    double ground_y = 0.0;
    double height_m = 60.0;
    double yaw_deg = 0.0;
    double horizontal_fov_deg = 80.0;
    double vertical_fov_deg = 50.0;
};

// The planning camera looks straight down. Screen coordinates are local boxels
// with the origin at the bottom-left of the planning window.
bool topdown_screen_to_ground(const TopDownView& view, double screen_x, double screen_y,
                              double screen_width, double screen_height, Vec2& out_world);
bool topdown_world_to_screen(const TopDownView& view, Vec2 world, double screen_width,
                             double screen_height, double& out_x, double& out_y);

// Drag-to-pan: moving the pointer right/up drags the map with it. Returns the
// new camera target for a viewport of screen_width x screen_height boxels.
Vec2 pan_target_by_pixels(const TopDownView& view, double dx_right, double dy_up,
                          double screen_width, double screen_height);

}  // namespace watergate
