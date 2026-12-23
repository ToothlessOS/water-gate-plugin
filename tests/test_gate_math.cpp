#include "gate_math.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::printf("test_gate_math.cpp:%d: CHECK(%s) failed\n", line, expression);
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

bool near(double a, double b, double eps = 1.0e-6) {
    return std::fabs(a - b) <= eps;
}

}  // namespace

int run_gate_math_tests() {
    using namespace watergate;

    CHECK(near(normalize_heading(-10.0), 350.0));
    CHECK(near(normalize_heading(720.0), 0.0));
    const Vec2 north = heading_vector(0.0);
    CHECK(near(north.x, 0.0));
    CHECK(near(north.z, -1.0));
    const Vec2 east = heading_vector(90.0);
    CHECK(near(east.x, 1.0, 1.0e-12));
    CHECK(near(east.z, 0.0, 1.0e-12));

    const GateLayout layout = compute_gate_layout(Vec2{10.0, 20.0}, 90.0, 50.0);
    CHECK(near(layout.left.x, -15.0));
    CHECK(near(layout.left.z, 20.0));
    CHECK(near(layout.right.x, 35.0));
    CHECK(near(layout.right.z, 20.0));
    CHECK(near(layout.left_heading_deg, 90.0));
    CHECK(near(layout.right_heading_deg, 270.0));

    // Symmetric ballistic arc: apex occurs at horizontal distance d and its
    // height is h. Verify with the closed-form equations of motion.
    for (double d : {12.0, 25.0, 45.0}) {
        for (double h : {9.5, 21.5, 37.5}) {
            const BallisticAim aim = ballistic_aim(d, h);
            const double theta = aim.elevation_deg * kDegToRad;
            const double vx = aim.speed_mps * std::cos(theta);
            const double vy = aim.speed_mps * std::sin(theta);
            const double t_apex = vy / kNormalGravityMps2;
            const double x_at_apex = vx * t_apex;
            const double y_at_apex = vy * t_apex - 0.5 * kNormalGravityMps2 * t_apex * t_apex;
            CHECK(near(x_at_apex, d, 1.0e-8));
            CHECK(near(y_at_apex, h, 1.0e-8));
            CHECK(aim.elevation_deg > 0.0 && aim.elevation_deg < 90.0);
            CHECK(aim.speed_mps > 0.0);
        }
    }
    const BallisticAim invalid = ballistic_aim(0.0, 10.0);
    CHECK(near(invalid.speed_mps, 0.0));

    // Wind-aware drag aim: integrate the particle ODE independently with a
    // midpoint scheme, then verify both the requested apex and launch angles.
    const auto verify_drag_aim = [&](Vec3 delta, Vec3 wind, double drag) {
        const WindAim aim = drag_apex_aim(delta, wind, drag);
        CHECK(aim.speed_mps > 0.0);
        CHECK(aim.time_to_apex_s > 0.0);
        const double launch_norm = std::sqrt(
            aim.launch_velocity_mps.x * aim.launch_velocity_mps.x +
            aim.launch_velocity_mps.y * aim.launch_velocity_mps.y +
            aim.launch_velocity_mps.z * aim.launch_velocity_mps.z);
        CHECK(near(launch_norm, aim.speed_mps, 1.0e-9));
        const double e = aim.elevation_deg * kDegToRad;
        const double h = aim.heading_deg * kDegToRad;
        CHECK(near(aim.launch_velocity_mps.y, aim.speed_mps * std::sin(e), 1.0e-9));
        CHECK(near(aim.launch_velocity_mps.x, aim.speed_mps * std::cos(e) * std::sin(h),
                   1.0e-9));
        CHECK(near(aim.launch_velocity_mps.z, -aim.speed_mps * std::cos(e) * std::cos(h),
                   1.0e-9));

        Vec3 p;
        Vec3 v = aim.launch_velocity_mps;
        const int steps = 6000;
        const double dt = aim.time_to_apex_s / static_cast<double>(steps);
        const auto acceleration = [&](const Vec3& velocity) {
            return Vec3{-drag * (velocity.x - wind.x), -drag * (velocity.y - wind.y) - 9.80665,
                        -drag * (velocity.z - wind.z)};
        };
        for (int i = 0; i < steps; ++i) {
            const Vec3 a1 = acceleration(v);
            const Vec3 v_mid{v.x + a1.x * dt * 0.5, v.y + a1.y * dt * 0.5,
                             v.z + a1.z * dt * 0.5};
            const Vec3 a_mid = acceleration(v_mid);
            p.x += v_mid.x * dt;
            p.y += v_mid.y * dt;
            p.z += v_mid.z * dt;
            v.x += a_mid.x * dt;
            v.y += a_mid.y * dt;
            v.z += a_mid.z * dt;
        }
        CHECK(near(p.x, delta.x, 2.0e-3));
        CHECK(near(p.y, delta.y, 2.0e-3));
        CHECK(near(p.z, delta.z, 2.0e-3));
        CHECK(std::fabs(v.y) < 2.0e-3);
        CHECK(near(v.x, aim.apex_velocity_mps.x, 2.0e-3));
        CHECK(near(v.z, aim.apex_velocity_mps.z, 2.0e-3));
        CHECK(std::fabs(aim.apex_velocity_mps.y) < 2.0e-3);
        const DragApexState state = drag_apex_state(aim.launch_velocity_mps, wind, drag);
        CHECK(near(state.time_s, aim.time_to_apex_s, 1.0e-8));
        CHECK(near(state.displacement.x, delta.x, 1.0e-6));
        CHECK(near(state.displacement.y, delta.y, 1.0e-6));
        CHECK(near(state.displacement.z, delta.z, 1.0e-6));
        CHECK(near(state.velocity.x, aim.apex_velocity_mps.x, 1.0e-6));
        CHECK(std::fabs(state.velocity.y) < 1.0e-6);
        CHECK(near(state.velocity.z, aim.apex_velocity_mps.z, 1.0e-6));
        return aim;
    };

    const WindAim no_drag = verify_drag_aim(Vec3{24.75, 21.3, 0.0}, Vec3{}, 0.0);
    const BallisticAim simple = ballistic_aim(24.75, 21.3);
    CHECK(near(no_drag.speed_mps, simple.speed_mps, 1.0e-8));
    CHECK(near(no_drag.elevation_deg, simple.elevation_deg, 1.0e-8));
    const WindAim no_drag_left = verify_drag_aim(Vec3{24.75, 21.3, 0.0}, Vec3{7.0, 0.0, 0.0}, 0.0);
    CHECK(near(no_drag_left.speed_mps, no_drag.speed_mps, 1.0e-8));

    const WindAim calm = verify_drag_aim(Vec3{24.75, 21.3, 0.0}, Vec3{}, 0.16);
    const WindAim calm_right = verify_drag_aim(Vec3{-24.75, 21.3, 0.0}, Vec3{}, 0.16);
    CHECK(calm.speed_mps > no_drag.speed_mps);  // drag needs extra launch energy
    CHECK(calm.time_to_apex_s < no_drag.time_to_apex_s);
    CHECK(near(normalize_heading(calm.heading_deg + 180.0), calm_right.heading_deg, 1.0e-8));
    CHECK(near(calm.speed_mps, calm_right.speed_mps, 1.0e-8));
    CHECK(near(calm.elevation_deg, calm_right.elevation_deg, 1.0e-8));

    const WindAim cross_left =
        verify_drag_aim(Vec3{24.75, 21.3, 0.0}, Vec3{7.0, 0.0, 0.0}, 0.16);
    const WindAim cross_right =
        verify_drag_aim(Vec3{-24.75, 21.3, 0.0}, Vec3{7.0, 0.0, 0.0}, 0.16);
    CHECK(cross_left.elevation_deg > calm.elevation_deg);
    CHECK(cross_right.elevation_deg < calm_right.elevation_deg);
    CHECK(cross_left.apex_velocity_mps.x > cross_right.apex_velocity_mps.x);
    CHECK(verify_drag_aim(Vec3{-12.0, 8.0, 34.0}, Vec3{3.0, 0.3, -5.0}, 0.16).speed_mps > 0.0);

    // Per-truck trimming: changing launch speed/angle changes where the apex
    // lies, so the crown emitter must use this state rather than the base aim.
    {
        const double trimmed_elevation = (calm.elevation_deg + 10.0) * kDegToRad;
        const double trimmed_speed = calm.speed_mps * 1.25;
        const Vec3 trimmed_launch{trimmed_speed * std::cos(trimmed_elevation), trimmed_speed * std::sin(trimmed_elevation), 0.0};
        const DragApexState boosted = drag_apex_state(trimmed_launch, Vec3{}, 0.16);
        CHECK(boosted.time_s > calm.time_to_apex_s);
        CHECK(boosted.displacement.y > 21.3 + 1.0);
        CHECK(boosted.displacement.x > 24.75 + 1.0);
        CHECK(boosted.velocity.y > -1.0e-5 && boosted.velocity.y < 1.0e-5);
        const DragApexState no_arc = drag_apex_state(Vec3{1.0, -1.0, 0.0}, Vec3{}, 0.16);
        CHECK(near(no_arc.time_s, 0.0));
        CHECK(near(no_arc.displacement.x, 0.0));
    }

    CHECK(near(drag_apex_aim(Vec3{0.0, 10.0, 0.0}, Vec3{}, 0.1).speed_mps, 0.0));
    CHECK(near(drag_apex_aim(Vec3{10.0, -1.0, 0.0}, Vec3{}, 0.1).speed_mps, 0.0));
    CHECK(near(drag_apex_aim(Vec3{10.0, 10.0, 0.0}, Vec3{}, -0.1).speed_mps, 0.0));
    CHECK(near(drag_apex_aim(Vec3{10.0, 10.0, 0.0}, Vec3{0.0, 100.0, 0.0}, 0.1).speed_mps,
               0.0));

    TopDownView view;
    view.target_x = 100.0;
    view.target_z = -50.0;
    view.ground_y = 7.0;
    view.height_m = 60.0;
    view.yaw_deg = 0.0;
    view.horizontal_fov_deg = 2.0 * std::atan(std::tan(70.0 * kDegToRad * 0.5) * 16.0 / 9.0) /
                             kDegToRad;
    view.vertical_fov_deg = 70.0;
    const double w = 1600.0;
    const double h = 900.0;

    Vec2 pointed;
    CHECK(topdown_screen_to_ground(view, w * 0.5, h * 0.5, w, h, pointed));
    CHECK(near(pointed.x, 100.0));
    CHECK(near(pointed.z, -50.0));
    CHECK(topdown_world_to_screen(view, pointed, w, h, pointed.x, pointed.z));
    CHECK(near(pointed.x, w * 0.5, 1.0e-6));
    CHECK(near(pointed.z, h * 0.5, 1.0e-6));

    // North-up, straight down: screen up is north (smaller z), screen right east.
    Vec2 north_point;
    Vec2 east_point;
    CHECK(topdown_screen_to_ground(view, w * 0.5, h * 0.75, w, h, north_point));
    CHECK(topdown_screen_to_ground(view, w * 0.75, h * 0.5, w, h, east_point));
    CHECK(north_point.z < view.target_z);
    CHECK(near(north_point.x, view.target_x));
    CHECK(east_point.x > view.target_x);
    CHECK(near(east_point.z, view.target_z));

    // Round-trip an arbitrary point. Pixels are converted to world metres.
    Vec2 test_world{120.0, -65.0};
    double px = 0.0;
    double py = 0.0;
    CHECK(topdown_world_to_screen(view, test_world, w, h, px, py));
    Vec2 back;
    CHECK(topdown_screen_to_ground(view, px, py, w, h, back));
    CHECK(near(back.x, test_world.x, 1.0e-8));
    CHECK(near(back.z, test_world.z, 1.0e-8));

    // A drag to the right should move the map centre left (east target
    // decreases for a north-up camera).
    const Vec2 panned = pan_target_by_pixels(view, 10.0, 0.0, w, h);
    CHECK(panned.x < view.target_x);
    CHECK(near(panned.z, view.target_z));
    const Vec2 panned_up = pan_target_by_pixels(view, 0.0, 10.0, w, h);
    CHECK(panned_up.z > view.target_z);  // dragging up pulls the map down
    const Vec2 panned_left = pan_target_by_pixels(view, -10.0, 0.0, w, h);
    CHECK(near(panned.x - view.target_x, -(panned_left.x - view.target_x), 1.0e-9));

    return g_failures;
}
