#include "truck_turret.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace watergate {
namespace {

constexpr double kAimConvergenceToleranceDeg = 1.0e-4;
constexpr int kMaxAimIterations = 32;

constexpr std::array<TurretRigSpec, kTruckModelCount> kTurretRigs = {{
    {},
    {
        true,
        15030,
        6978,
        {{1106, 120}, {2316, 10}},
        0.0,
        3.27914095,
        -4.3696489,
        1981214u,
    },
    {
        true,
        20994,
        6978,
        {{1106, 120}, {2316, 10}},
        0.0,
        3.27914095,
        -4.3696489,
        2086331u,
    },
    {
        true,
        21342,
        6978,
        {{1106, 120}, {2316, 10}},
        0.0,
        3.27914095,
        -5.9696489,
        2223944u,
    },
}};

std::string_view trim_view(std::string_view value) {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t' ||
                              value.front() == '\r' || value.front() == '\n')) {
        value.remove_prefix(1);
    }
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t' ||
                              value.back() == '\r' || value.back() == '\n')) {
        value.remove_suffix(1);
    }
    return value;
}

bool is_target_tris(std::string_view line, int start, int count) {
    std::istringstream stream(std::string(trim_view(line)));
    std::string command;
    int parsed_start = 0;
    int parsed_count = 0;
    if (!(stream >> command >> parsed_start >> parsed_count)) return false;
    return command == "TRIS" && parsed_start == start && parsed_count == count;
}

void append_rotation(std::ostringstream& out, int start, int count, const TurretRigSpec& rig) {
    out << std::fixed << std::setprecision(6);
    out << "ANIM_begin\n";
    out << "ANIM_trans " << rig.pivot_x_m << ' ' << rig.pivot_y_m << ' ' << rig.pivot_z_m << ' '
        << rig.pivot_x_m << ' ' << rig.pivot_y_m << ' ' << rig.pivot_z_m << " 0 0 none\n";
    out << "ANIM_rotate 0 1 0 -180 180 -180 180 " << kTurretYawDref << "\n";
    out << "ANIM_trans " << -rig.pivot_x_m << ' ' << -rig.pivot_y_m << ' ' << -rig.pivot_z_m << ' '
        << -rig.pivot_x_m << ' ' << -rig.pivot_y_m << ' ' << -rig.pivot_z_m << " 0 0 none\n";
    out << "ANIM_begin\n";
    out << "ANIM_trans " << rig.pivot_x_m << ' ' << rig.pivot_y_m << ' ' << rig.pivot_z_m << ' '
        << rig.pivot_x_m << ' ' << rig.pivot_y_m << ' ' << rig.pivot_z_m << " 0 0 none\n";
    out << "ANIM_rotate 1 0 0 -90 90 -90 90 " << kTurretPitchDref << "\n";
    out << "ANIM_trans " << -rig.pivot_x_m << ' ' << -rig.pivot_y_m << ' ' << -rig.pivot_z_m << ' '
        << -rig.pivot_x_m << ' ' << -rig.pivot_y_m << ' ' << -rig.pivot_z_m << " 0 0 none\n";
    out << "TRIS " << start << ' ' << count << "\n";
    out << "ANIM_end\n";
    out << "ANIM_end\n";
}

Vec3 rotate_x(const Vec3& v, double degrees) {
    const double angle = degrees * kDegToRad;
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return Vec3{v.x, c * v.y - s * v.z, s * v.y + c * v.z};
}

Vec3 rotate_y(const Vec3& v, double degrees) {
    const double angle = degrees * kDegToRad;
    const double c = std::cos(angle);
    const double s = std::sin(angle);
    return Vec3{c * v.x + s * v.z, v.y, -s * v.x + c * v.z};
}

Vec3 sub(const Vec3& a, const Vec3& b) {
    return Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 add(const Vec3& a, const Vec3& b) {
    return Vec3{a.x + b.x, a.y + b.y, a.z + b.z};
}

bool tuned_aim(const WindAim& base, const TruckWaterTuning& tuning, const Vec3& wind,
               double jet_drag_per_s, WindAim& out) {
    if (!(base.speed_mps > 0.0) || !std::isfinite(base.speed_mps)) return false;
    WindAim tuned = base;
    const double speed = base.speed_mps * static_cast<double>(tuning.speed_scale);
    const double elevation =
        std::clamp(base.elevation_deg + static_cast<double>(tuning.elevation_offset_deg), 5.0,
                   88.0);
    const double heading = base.heading_deg * kDegToRad;
    const double elevation_rad = elevation * kDegToRad;
    tuned.speed_mps = speed;
    tuned.elevation_deg = elevation;
    tuned.launch_velocity_mps =
        Vec3{speed * std::cos(elevation_rad) * std::sin(heading), speed * std::sin(elevation_rad),
             -speed * std::cos(elevation_rad) * std::cos(heading)};
    const DragApexState apex =
        drag_apex_state(tuned.launch_velocity_mps, wind, jet_drag_per_s);
    if (apex.time_s > 0.0 && std::isfinite(apex.time_s)) {
        tuned.time_to_apex_s = apex.time_s;
        tuned.apex_velocity_mps = apex.velocity;
        out = tuned;
        return true;
    }
    out = base;
    return true;
}

}  // namespace

const TurretRigSpec* truck_turret_rig(TruckModel model) {
    const TurretRigSpec& rig =
        kTurretRigs[static_cast<std::size_t>(truck_model_index(model))];
    return rig.enabled ? &rig : nullptr;
}

bool rig_truck_obj_text(std::string_view source, const TurretRigSpec& rig, std::string& out,
                        std::string& error) {
    out.clear();
    error.clear();
    if (!rig.enabled || rig.draw_count_indices <= 0 || rig.draw_count_indices % 3 != 0) {
        error = "Invalid turret rig specification.";
        return false;
    }
    std::ostringstream result;
    int matches = 0;
    std::size_t position = 0;
    while (position < source.size()) {
        std::size_t line_end = source.find('\n', position);
        const bool has_newline = line_end != std::string_view::npos;
        if (!has_newline) line_end = source.size();
        const std::string_view line = source.substr(position, line_end - position);
        if (is_target_tris(line, rig.draw_start_indices, rig.draw_count_indices)) {
            ++matches;
            int cursor_tris = 0;
            const int total_tris = rig.draw_count_indices / 3;
            for (int run = 0; run < 2; ++run) {
                const int fixed_start = rig.fixed_triangle_runs[run][0];
                const int fixed_count = rig.fixed_triangle_runs[run][1];
                if (fixed_start < cursor_tris || fixed_count <= 0 ||
                    fixed_start + fixed_count > total_tris) {
                    error = "Invalid fixed triangle run in turret rig.";
                    return false;
                }
                const int moving_tris = fixed_start - cursor_tris;
                if (moving_tris > 0) {
                    append_rotation(result, rig.draw_start_indices + cursor_tris * 3,
                                    moving_tris * 3, rig);
                }
                result << "TRIS " << rig.draw_start_indices + fixed_start * 3 << ' '
                       << fixed_count * 3 << '\n';
                cursor_tris = fixed_start + fixed_count;
            }
            if (cursor_tris < total_tris) {
                append_rotation(result, rig.draw_start_indices + cursor_tris * 3,
                                (total_tris - cursor_tris) * 3, rig);
            }
        } else {
            result << line;
            if (has_newline) result << '\n';
        }
        if (!has_newline) break;
        position = line_end + 1;
    }
    if (matches != 1) {
        error = matches == 0 ? "Expected turret draw command was not found."
                             : "Expected turret draw command matched more than once.";
        return false;
    }
    out = result.str();
    return true;
}

bool rewrite_rig_texture_paths(std::string_view text, const std::filesystem::path& source_dir,
                               const std::filesystem::path& output_dir, std::string& out,
                               std::string& error) {
    out.clear();
    error.clear();
    out.reserve(text.size() + 256);
    std::size_t position = 0;
    while (position < text.size()) {
        std::size_t line_end = text.find('\n', position);
        const bool has_newline = line_end != std::string_view::npos;
        if (!has_newline) line_end = text.size();
        const std::string_view line = trim_view(text.substr(position, line_end - position));
        const std::size_t keyword_end = line.find_first_of(" \t");
        const std::string_view keyword =
            keyword_end == std::string_view::npos ? line : line.substr(0, keyword_end);
        const bool is_texture = keyword == "TEXTURE" || keyword == "TEXTURE_NORMAL" ||
                                keyword == "TEXTURE_LIT";
        if (is_texture) {
            if (keyword_end == std::string_view::npos) {
                error = "Texture record has no path.";
                return false;
            }
            const std::string_view relative_path = trim_view(line.substr(keyword_end));
            std::error_code ec;
            std::filesystem::path target =
                std::filesystem::absolute(source_dir / std::filesystem::u8path(std::string(relative_path)),
                                          ec)
                    .lexically_normal();
            if (ec || relative_path.empty()) {
                error = "Could not resolve texture path " + std::string(relative_path);
                return false;
            }
            if (!std::filesystem::exists(target, ec)) {
                std::filesystem::path dds_target = target;
                dds_target.replace_extension(".dds");
                if (std::filesystem::exists(dds_target, ec)) target = dds_target;
            }
            if (!std::filesystem::exists(target, ec)) {
                error = "Referenced texture was not found: " + target.u8string();
                return false;
            }
            const std::string filename = target.filename().u8string();
            if (filename.empty() ||
                filename.find_first_of(" \t\r\n") != std::string::npos) {
                error = "Texture filename cannot be represented in an OBJ TEXTURE record.";
                return false;
            }
            const std::filesystem::path cache_texture_dir = output_dir / "textures";
            std::filesystem::create_directories(cache_texture_dir, ec);
            if (ec) {
                error = "Could not create rig texture cache: " + ec.message();
                return false;
            }
            const std::filesystem::path destination = cache_texture_dir / filename;
            std::filesystem::copy_file(target, destination,
                                       std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) {
                error = "Could not cache turret texture " + target.u8string() + ": " +
                        ec.message();
                return false;
            }
            out += keyword;
            out += '\t';
            out += "textures/";
            out += filename;
            out += '\n';
        } else {
            out.append(text.substr(position, line_end - position));
            if (has_newline) out += '\n';
        }
        if (!has_newline) break;
        position = line_end + 1;
    }
    return true;
}

double normalize_signed_deg(double angle_deg) {
    double value = std::fmod(angle_deg + 180.0, 360.0);
    if (value < 0.0) value += 360.0;
    return value - 180.0;
}

TurretAngles turret_angles_for_aim(const TurretRigSpec& rig, double truck_heading_deg,
                                   double aim_heading_deg, double aim_elevation_deg) {
    TurretAngles angles;
    if (!rig.enabled) return angles;
    angles.yaw_deg = normalize_signed_deg(truck_heading_deg - aim_heading_deg);
    angles.pitch_deg = aim_elevation_deg;
    return angles;
}

TurretPose evaluate_turret_pose(const TruckModelInfo& info, const TurretRigSpec& rig,
                                TurretAngles angles) {
    const Vec3 pivot{rig.pivot_x_m, rig.pivot_y_m, rig.pivot_z_m};
    const Vec3 resting_mouth{static_cast<double>(info.nozzle_lateral_m),
                             static_cast<double>(info.nozzle_height_m),
                             -static_cast<double>(info.nozzle_forward_m)};
    const Vec3 transformed_mouth =
        rotate_y(rotate_x(sub(resting_mouth, pivot), angles.pitch_deg), angles.yaw_deg);
    const Vec3 resting_axis{0.0, 0.0, -1.0};
    const Vec3 transformed_axis =
        rotate_y(rotate_x(resting_axis, angles.pitch_deg), angles.yaw_deg);
    return TurretPose{add(pivot, transformed_mouth), transformed_axis};
}

TurretAimSolution solve_turret_aim(const TruckModelInfo& info, const TurretRigSpec& rig,
                                   double truck_heading_deg, Vec2 truck_position,
                                   double truck_ground_y, Vec2 apex_center, double apex_y,
                                   const Vec3& wind, const TruckWaterTuning& tuning,
                                   double jet_drag_per_s) {
    TurretAimSolution solution;
    if (!rig.enabled) return solution;

    const double heading_rad = truck_heading_deg * kDegToRad;
    const double c = std::cos(heading_rad);
    const double s = std::sin(heading_rad);
    const auto aim_at = [&](TurretAngles angles, TurretPose& pose, WindAim& tuned) {
        pose = evaluate_turret_pose(info, rig, angles);
        const Vec3& local = pose.mouth_local;
        const double nozzle_x = truck_position.x + local.x * c - local.z * s;
        const double nozzle_z = truck_position.z + local.x * s + local.z * c;
        const double nozzle_y = truck_ground_y + local.y;
        const Vec3 to_apex{apex_center.x - nozzle_x, apex_y - nozzle_y,
                           apex_center.z - nozzle_z};
        const WindAim base = drag_apex_aim(to_apex, wind, jet_drag_per_s);
        if (!tuned_aim(base, tuning, wind, jet_drag_per_s, tuned)) return false;
        return true;
    };

    TurretAngles angles;
    TurretPose pose;
    WindAim tuned;
    bool converged = false;
    for (int iteration = 1; iteration <= kMaxAimIterations; ++iteration) {
        if (!aim_at(angles, pose, tuned)) return solution;
        const TurretAngles next = turret_angles_for_aim(
            rig, truck_heading_deg, tuned.heading_deg, tuned.elevation_deg);
        const double error =
            std::max(std::fabs(next.yaw_deg - angles.yaw_deg),
                     std::fabs(next.pitch_deg - angles.pitch_deg));
        angles = next;
        solution.iterations = iteration;
        if (error < kAimConvergenceToleranceDeg) {
            converged = true;
            break;
        }
    }
    if (!aim_at(angles, pose, tuned)) return solution;
    solution.valid = true;
    solution.converged = converged;
    solution.aim = tuned;
    solution.angles = angles;
    solution.mouth_local = pose.mouth_local;
    return solution;
}

}  // namespace watergate
