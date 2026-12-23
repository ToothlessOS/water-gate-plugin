#include "gate_math.h"

#include <algorithm>

namespace watergate {

double normalize_heading(double heading_deg) {
    double value = std::fmod(heading_deg, 360.0);
    if (value < 0.0) value += 360.0;
    return value;
}

Vec2 heading_vector(double heading_deg) {
    const double rad = heading_deg * kDegToRad;
    return Vec2{std::sin(rad), -std::cos(rad)};
}

GateLayout compute_gate_layout(Vec2 centre, double gate_heading_deg, double span_m) {
    const Vec2 axis = heading_vector(gate_heading_deg);
    const double half = span_m * 0.5;
    GateLayout layout;
    layout.left = Vec2{centre.x - axis.x * half, centre.z - axis.z * half};
    layout.right = Vec2{centre.x + axis.x * half, centre.z + axis.z * half};
    layout.left_heading_deg = normalize_heading(gate_heading_deg);
    layout.right_heading_deg = normalize_heading(gate_heading_deg + 180.0);
    return layout;
}

BallisticAim ballistic_aim(double horizontal_distance_m, double apex_height_above_nozzle_m,
                           double gravity_mps2) {
    BallisticAim result;
    const double d = horizontal_distance_m;
    const double h = apex_height_above_nozzle_m;
    const double g = gravity_mps2;
    if (!(d > 0.0) || !(h > 0.0) || !(g > 0.0)) {
        return result;
    }

    // At the apex vy = 0. With vx constant, vy0 = sqrt(2gh) and
    // t_apex = d / vx, so tan(theta) = 2h / d and v0^2 = g(4h^2 + d^2)/(2h).
    const double tan_theta = (2.0 * h) / d;
    result.elevation_deg = std::atan(tan_theta) / kDegToRad;
    result.speed_mps = std::sqrt(g * (4.0 * h * h + d * d) / (2.0 * h));
    return result;
}

WindAim drag_apex_aim(const Vec3& displacement_to_apex, const Vec3& wind,
                      double drag_per_s, double gravity_mps2) {
    WindAim result;
    const Vec3 delta = displacement_to_apex;
    const double horizontal_distance = std::hypot(delta.x, delta.z);
    if (!(horizontal_distance > 1.0e-6) || !(delta.y > 0.0) || !(gravity_mps2 > 0.0) ||
        !(drag_per_s >= 0.0) || !std::isfinite(drag_per_s) || !std::isfinite(wind.x) ||
        !std::isfinite(wind.y) || !std::isfinite(wind.z)) {
        return result;
    }

    Vec3 v0;
    double time_s = 0.0;
    if (drag_per_s < 1.0e-9) {
        // No drag: vertical motion is independent of wind.
        time_s = std::sqrt(2.0 * delta.y / gravity_mps2);
        v0.x = delta.x / time_s;
        v0.y = gravity_mps2 * time_s;
        v0.z = delta.z / time_s;
    } else {
        const double terminal_acceleration = gravity_mps2 / drag_per_s - wind.y;
        if (!(terminal_acceleration > 0.0)) return result;
        const auto apex_height = [&](double t) {
            const double x = drag_per_s * t;
            if (x > 50.0) return 1.0e300;
            return terminal_acceleration * (std::expm1(x) / drag_per_s - t);
        };
        double lo = 0.0;
        double hi = 10.0;
        if (apex_height(hi) < delta.y) return result;
        for (int i = 0; i < 64; ++i) {
            const double mid = 0.5 * (lo + hi);
            if (apex_height(mid) < delta.y) {
                lo = mid;
            } else {
                hi = mid;
            }
        }
        time_s = 0.5 * (lo + hi);
        // Horizontal displacement under linear drag:
        //   dx = wind.x * t + (v0.x - wind.x) * (1 - exp(-drag*t)) / drag.
        const double travel = -std::expm1(-drag_per_s * time_s) / drag_per_s;
        v0.x = wind.x + (delta.x - wind.x * time_s) / travel;
        v0.z = wind.z + (delta.z - wind.z * time_s) / travel;
        v0.y = terminal_acceleration * std::expm1(drag_per_s * time_s);
    }

    const double horizontal_speed = std::hypot(v0.x, v0.z);
    result.speed_mps = std::sqrt(horizontal_speed * horizontal_speed + v0.y * v0.y);
    if (!(result.speed_mps > 0.0) || !std::isfinite(result.speed_mps)) return result;
    result.elevation_deg = std::atan2(v0.y, horizontal_speed) / kDegToRad;
    result.heading_deg = normalize_heading(std::atan2(v0.x, -v0.z) / kDegToRad);
    result.time_to_apex_s = time_s;
    result.launch_velocity_mps = v0;
    const DragApexState apex = drag_apex_state(v0, wind, drag_per_s, gravity_mps2);
    if (!(apex.time_s > 0.0)) return WindAim{};
    result.apex_velocity_mps = apex.velocity;
    return result;
}

DragApexState drag_apex_state(const Vec3& launch_velocity, const Vec3& wind,
                              double drag_per_s, double gravity_mps2) {
    DragApexState result;
    if (!(launch_velocity.y > 0.0) || !(gravity_mps2 > 0.0) || !(drag_per_s >= 0.0) ||
        !std::isfinite(drag_per_s) || !std::isfinite(launch_velocity.x) ||
        !std::isfinite(launch_velocity.y) || !std::isfinite(launch_velocity.z) ||
        !std::isfinite(wind.x) || !std::isfinite(wind.y) || !std::isfinite(wind.z)) {
        return result;
    }
    if (drag_per_s < 1.0e-9) {
        const double time_s = launch_velocity.y / gravity_mps2;
        result.time_s = time_s;
        result.displacement = Vec3{launch_velocity.x * time_s,
                                   launch_velocity.y * time_s -
                                       0.5 * gravity_mps2 * time_s * time_s,
                                   launch_velocity.z * time_s};
        result.velocity = Vec3{launch_velocity.x, 0.0, launch_velocity.z};
        return result;
    }

    const double gravity_over_drag = gravity_mps2 / drag_per_s;
    const double numerator = gravity_over_drag - wind.y;
    const double denominator = launch_velocity.y - wind.y + gravity_over_drag;
    if (!(numerator > 0.0) || !(denominator > numerator)) return result;
    const double decay = numerator / denominator;
    const double time_s = -std::log(decay) / drag_per_s;
    const double travel = (1.0 - decay) / drag_per_s;
    result.time_s = time_s;
    result.displacement = Vec3{
        wind.x * time_s + (launch_velocity.x - wind.x) * travel,
        wind.y * time_s - gravity_over_drag * time_s +
            (launch_velocity.y - wind.y + gravity_over_drag) * travel,
        wind.z * time_s + (launch_velocity.z - wind.z) * travel,
    };
    result.velocity = Vec3{
        wind.x + (launch_velocity.x - wind.x) * decay,
        wind.y - gravity_over_drag + (launch_velocity.y - wind.y + gravity_over_drag) * decay,
        wind.z + (launch_velocity.z - wind.z) * decay,
    };
    return result;
}

namespace {

struct Basis {
    Vec2 right;
    Vec2 forward;
    double tan_h = 0.0;
    double tan_v = 0.0;
};

Basis make_basis(const TopDownView& view) {
    const double yaw = view.yaw_deg * kDegToRad;
    Basis b;
    b.forward = Vec2{std::sin(yaw), -std::cos(yaw)};
    b.right = Vec2{std::cos(yaw), std::sin(yaw)};
    b.tan_h = std::tan(std::clamp(view.horizontal_fov_deg, 5.0, 175.0) * 0.5 * kDegToRad);
    b.tan_v = std::tan(std::clamp(view.vertical_fov_deg, 5.0, 175.0) * 0.5 * kDegToRad);
    return b;
}

}  // namespace

bool topdown_screen_to_ground(const TopDownView& view, double screen_x, double screen_y,
                              double screen_width, double screen_height, Vec2& out_world) {
    if (!(screen_width > 0.0) || !(screen_height > 0.0) || !(view.height_m > 0.0)) {
        return false;
    }
    const Basis b = make_basis(view);
    if (!(b.tan_h > 0.0) || !(b.tan_v > 0.0)) return false;

    const double nx = (2.0 * screen_x / screen_width) - 1.0;
    const double ny = (2.0 * screen_y / screen_height) - 1.0;
    const double sx = nx * b.tan_h * view.height_m;
    const double sy = ny * b.tan_v * view.height_m;
    out_world.x = view.target_x + b.right.x * sx + b.forward.x * sy;
    out_world.z = view.target_z + b.right.z * sx + b.forward.z * sy;
    return std::isfinite(out_world.x) && std::isfinite(out_world.z);
}

bool topdown_world_to_screen(const TopDownView& view, Vec2 world, double screen_width,
                             double screen_height, double& out_x, double& out_y) {
    if (!(screen_width > 0.0) || !(screen_height > 0.0) || !(view.height_m > 0.0)) {
        return false;
    }
    const Basis b = make_basis(view);
    const double span_x = std::max(1.0e-6, b.tan_h * view.height_m);
    const double span_y = std::max(1.0e-6, b.tan_v * view.height_m);
    const double dx = world.x - view.target_x;
    const double dz = world.z - view.target_z;
    const double rx = dx * b.right.x + dz * b.right.z;
    const double fy = dx * b.forward.x + dz * b.forward.z;
    const double nx = std::clamp(rx / span_x, -1.0, 1.0);
    const double ny = std::clamp(fy / span_y, -1.0, 1.0);
    out_x = (nx + 1.0) * 0.5 * screen_width;
    out_y = (ny + 1.0) * 0.5 * screen_height;
    return true;
}

Vec2 pan_target_by_pixels(const TopDownView& view, double dx_right, double dy_up,
                          double screen_width, double screen_height) {
    if (!(screen_width > 0.0) || !(screen_height > 0.0)) {
        return Vec2{view.target_x, view.target_z};
    }
    const Basis b = make_basis(view);
    const double world_per_px_x = (2.0 * view.height_m * b.tan_h) / screen_width;
    const double world_per_px_y = (2.0 * view.height_m * b.tan_v) / screen_height;
    const double sx = dx_right * world_per_px_x;
    const double sy = dy_up * world_per_px_y;
    return Vec2{
        view.target_x - (b.right.x * sx + b.forward.x * sy),
        view.target_z - (b.right.z * sx + b.forward.z * sy),
    };
}

}  // namespace watergate
