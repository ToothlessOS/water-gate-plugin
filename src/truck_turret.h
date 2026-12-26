#pragma once

#include "gate_math.h"
#include "settings.h"

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

namespace watergate {

// Names used by the runtime-derived animated OBJ. They must be registered
// before that object is loaded; X-Plane supplies each truck instance its own
// values through XPLMInstanceSetPosition.
inline constexpr char kTurretYawDref[] = "watergate/turret/yaw_deg";
inline constexpr char kTurretPitchDref[] = "watergate/turret/pitch_deg";

// A small subset of the stock Striker roof monitor is wrapped in animation
// commands. Triangle ranges are measured in the built-in X-Plane 12.4.4-r2
// models. source_size is a version guard: an unknown asset revision falls back
// to the unmodified static model instead of receiving a wrong rig.
struct TurretRigSpec {
    bool enabled = false;
    int draw_start_indices = 0;
    int draw_count_indices = 0;
    // Half-open triangle runs within the main draw command that stay fixed.
    int fixed_triangle_runs[2][2] = {{0, 0}, {0, 0}};
    double pivot_x_m = 0.0;
    double pivot_y_m = 0.0;
    double pivot_z_m = 0.0;
    std::size_t source_size_bytes = 0;
};

const TurretRigSpec* truck_turret_rig(TruckModel model);

// Replace the stock main-turret draw range with two animation-wrapped moving
// ranges and two fixed socket ranges. All vertex/index tables and every other
// draw command are copied verbatim.
bool rig_truck_obj_text(std::string_view source, const TurretRigSpec& rig, std::string& out,
                        std::string& error);
// Copy each referenced original texture into <output_dir>/textures and replace
// the OBJ record with a space-free relative path. X-Plane splits TEXTURE
// records on whitespace, so paths through directories such as "default
// scenery" cannot be referenced directly from the local rig cache.
bool rewrite_rig_texture_paths(std::string_view text, const std::filesystem::path& source_dir,
                               const std::filesystem::path& output_dir, std::string& out,
                               std::string& error);

struct TurretAngles {
    double yaw_deg = 0.0;    // positive turns toward the truck's left
    double pitch_deg = 0.0;  // positive raises the nozzle
};

struct TurretPose {
    Vec3 mouth_local;  // outlet centre relative to the stock OBJ origin
    Vec3 axis_local;   // unit nozzle axis in the stock OBJ coordinate frame
};

double normalize_signed_deg(double angle_deg);
TurretAngles turret_angles_for_aim(const TurretRigSpec& rig, double truck_heading_deg,
                                   double aim_heading_deg, double aim_elevation_deg);
TurretPose evaluate_turret_pose(const TruckModelInfo& info, const TurretRigSpec& rig,
                                TurretAngles angles);

struct TurretAimSolution {
    bool valid = false;
    bool converged = false;
    int iterations = 0;
    WindAim aim;
    TurretAngles angles;
    Vec3 mouth_local;
};

// Solve the coupled nozzle-direction / outlet-position problem: rotating the
// monitor moves its mouth, and the drag-aim required to reach the apex depends
// on where that mouth is. The fixed point uses the fully tuned aim (final
// heading, elevation trim, speed scale and drag) so the visible nozzle and the
// first particle velocities agree at steady state.
TurretAimSolution solve_turret_aim(const TruckModelInfo& info, const TurretRigSpec& rig,
                                   double truck_heading_deg, Vec2 truck_position,
                                   double truck_ground_y, Vec2 apex_center,
                                   double apex_y, const Vec3& wind,
                                   const TruckWaterTuning& tuning, double jet_drag_per_s);

}  // namespace watergate
