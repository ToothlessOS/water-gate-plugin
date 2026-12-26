#include "truck_turret.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::printf("test_truck_turret.cpp:%d: CHECK(%s) failed\n", line, expression);
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

bool near(double a, double b, double eps = 1.0e-5) {
    return std::fabs(a - b) <= eps;
}

int count_text(const std::string& text, const char* needle) {
    int count = 0;
    std::size_t at = 0;
    while ((at = text.find(needle, at)) != std::string::npos) {
        ++count;
        at += std::char_traits<char>::length(needle);
    }
    return count;
}

}  // namespace

int run_truck_turret_tests() {
    using namespace watergate;

    CHECK(truck_turret_rig(TruckModel::SmallFireTruck) == nullptr);
    for (TruckModel model : {TruckModel::Striker4x4, TruckModel::Striker6x6,
                             TruckModel::Striker8x8}) {
        const TurretRigSpec* rig = truck_turret_rig(model);
        CHECK(rig != nullptr);
        if (rig == nullptr) continue;
        CHECK(rig->enabled);
        CHECK(rig->draw_count_indices == 6978);
        CHECK(rig->fixed_triangle_runs[0][0] == 1106);
        CHECK(rig->fixed_triangle_runs[0][1] == 120);
        CHECK(rig->fixed_triangle_runs[1][0] == 2316);
        CHECK(rig->fixed_triangle_runs[1][1] == 10);
        CHECK(near(rig->pivot_y_m, 3.27914095));
    }
    CHECK(near(truck_turret_rig(TruckModel::Striker8x8)->pivot_z_m, -5.9696489));
    CHECK(near(truck_turret_rig(TruckModel::Striker4x4)->pivot_z_m, -4.3696489));

    // Runtime text surgery: one draw call becomes four consecutive ranges.
    // Moving ranges are wrapped in yaw/pitch animation, socket ranges stay
    // static, and unrelated commands are byte-for-byte untouched.
    const TurretRigSpec& rig4 = *truck_turret_rig(TruckModel::Striker4x4);
    const std::string source =
        "I\n800\nOBJ\nATTR_LOD 0 500\n\tTRIS 15030 6978\n\tTRIS 15039 84\nATTR_LOD 0 2000\n";
    std::string rigged;
    std::string error;
    CHECK(rig_truck_obj_text(source, rig4, rigged, error));
    CHECK(error.empty());
    CHECK(count_text(rigged, "ANIM_begin\n") == 4);
    CHECK(count_text(rigged, "ANIM_end\n") == 4);
    CHECK(count_text(rigged, "ANIM_rotate 0 1 0 -180 180 -180 180 watergate/turret/yaw_deg\n") == 2);
    CHECK(count_text(rigged, "ANIM_rotate 1 0 0 -90 90 -90 90 watergate/turret/pitch_deg\n") == 2);
    CHECK(rigged.find("TRIS 15030 3318\n") != std::string::npos);
    CHECK(rigged.find("TRIS 18348 360\n") != std::string::npos);
    CHECK(rigged.find("TRIS 18708 3270\n") != std::string::npos);
    CHECK(rigged.find("TRIS 21978 30\n") != std::string::npos);
    CHECK(rigged.find("TRIS 15039 84\n") != std::string::npos);
    CHECK(rigged.find("TRIS 15030 6978\n") == std::string::npos);
    CHECK(rigged.find("I\n800\nOBJ\nATTR_LOD 0 500\n") == 0);
    CHECK(rigged.find("ATTR_LOD 0 2000\n") != std::string::npos);

    std::string rejected;
    CHECK(!rig_truck_obj_text("I\n800\nOBJ\n\tTRIS 15030 6975\n", rig4, rejected, error));
    CHECK(!error.empty());
    CHECK(rejected.empty());
    CHECK(!rig_truck_obj_text("I\n800\nOBJ\n\tTRIS 15030 6978\n\tTRIS 15030 6978\n", rig4,
                              rejected, error));

    // The runtime cache lives outside the stock scenery folder, so texture
    // records must be redirected relative to it. Albedo is referenced as PNG
    // by X-Plane's OBJ but may exist only as DDS; the normal map remains PNG.
    namespace fs = std::filesystem;
    const fs::path test_root = fs::temp_directory_path() / "watergate_turret_test";
    std::error_code cleanup_ec;
    fs::remove_all(test_root, cleanup_ec);
    const fs::path source_dir =
        test_root / "Resources" / "default scenery" / "airport scenery" / "Common_Elements" /
        "fire_department";
    const fs::path texture_dir = source_dir.parent_path().parent_path() / "textures";
    const fs::path cache_dir =
        test_root / "Resources" / "plugins" / "WaterGate" / "cache" / "turret_rig";
    fs::create_directories(texture_dir);
    fs::create_directories(cache_dir);
    std::ofstream(texture_dir / "striker_a_ALB.dds", std::ios::binary) << "dds";
    std::ofstream(texture_dir / "striker_NML.png", std::ios::binary) << "png";
    const std::string texture_source =
        "I\n800\nOBJ\nTEXTURE\t../../textures/striker_a_ALB.png\n"
        "TEXTURE_NORMAL\t../../textures/striker_NML.png\n"
        "VT 0 0 0 0 1 0 0 0\n";
    std::string redirected;
    CHECK(rewrite_rig_texture_paths(texture_source, source_dir, cache_dir, redirected, error));
    CHECK(redirected.find("VT 0 0 0 0 1 0 0 0\n") != std::string::npos);
    std::istringstream redirected_lines(redirected);
    std::string first_line;
    std::string second_line;
    std::string header_line;
    std::getline(redirected_lines, header_line);
    std::getline(redirected_lines, header_line);
    std::getline(redirected_lines, header_line);
    std::getline(redirected_lines, first_line);
    std::getline(redirected_lines, second_line);
    CHECK(first_line.rfind("TEXTURE\t", 0) == 0);
    CHECK(first_line.find("striker_a_ALB.dds") != std::string::npos);
    CHECK(second_line.rfind("TEXTURE_NORMAL\t", 0) == 0);
    CHECK(second_line.find("striker_NML.png") != std::string::npos);
    // Paths must stay whitespace-free: X-Plane's OBJ loader truncates a
    // TEXTURE record at the first space (the original ".../default scenery/"
    // path failed and rendered the whole truck untextured).
    CHECK(first_line == "TEXTURE\ttextures/striker_a_ALB.dds");
    CHECK(second_line == "TEXTURE_NORMAL\ttextures/striker_NML.png");
    const auto path_after_tab = [](const std::string& line) {
        return fs::u8path(line.substr(line.find('\t') + 1));
    };
    CHECK(fs::exists((cache_dir / path_after_tab(first_line)).lexically_normal()));
    CHECK(fs::exists((cache_dir / path_after_tab(second_line)).lexically_normal()));
    CHECK(fs::exists(cache_dir / "textures" / "striker_a_ALB.dds"));
    CHECK(fs::exists(cache_dir / "textures" / "striker_NML.png"));
    std::ifstream copied_dds(cache_dir / "textures" / "striker_a_ALB.dds", std::ios::binary);
    std::string copied_dds_text((std::istreambuf_iterator<char>(copied_dds)),
                                std::istreambuf_iterator<char>());
    CHECK(copied_dds_text == "dds");
    CHECK(!rewrite_rig_texture_paths("TEXTURE\t../../textures/missing.png\n", source_dir,
                                     cache_dir, redirected, error));
    CHECK(!error.empty());
    fs::remove_all(test_root, cleanup_ec);

    // If the actual built-in asset is installed, verify its real index layout
    // still matches the guarded rig table. On systems without X-Plane this
    // check is skipped; the synthetic checks above still cover our transform.
    const fs::path actual_source =
        fs::path("D:/SteamLibrary/steamapps/common/X-Plane 12/Resources/default scenery/"
                 "airport scenery/Common_Elements/fire_department/striker_4x4_1.obj");
    std::error_code exists_ec;
    if (fs::exists(actual_source, exists_ec)) {
        CHECK(fs::file_size(actual_source) == rig4.source_size_bytes);
        std::ifstream in(actual_source, std::ios::binary);
        std::ostringstream buffer;
        buffer << in.rdbuf();
        std::string actual_rigged;
        CHECK(rig_truck_obj_text(buffer.str(), rig4, actual_rigged, error));
        CHECK(count_text(actual_rigged, "ANIM_begin\n") == 4);
        CHECK(count_text(actual_rigged, "TRIS 15030 3318\n") == 1);
        CHECK(count_text(actual_rigged, "TRIS 18348 360\n") == 1);
        CHECK(count_text(actual_rigged, "TRIS 18708 3270\n") == 1);
        CHECK(count_text(actual_rigged, "TRIS 21978 30\n") == 1);
        std::string actual_with_textures;
        CHECK(rewrite_rig_texture_paths(actual_rigged, actual_source.parent_path(), cache_dir,
                                        actual_with_textures, error));
        CHECK(actual_with_textures.find("TEXTURE\ttextures/striker_a_ALB.dds\n") !=
              std::string::npos);
        CHECK(actual_with_textures.find("TEXTURE_NORMAL\ttextures/striker_NML.png\n") !=
              std::string::npos);
        CHECK(actual_with_textures.find("striker_a_ALB.dds") != std::string::npos);
        CHECK(actual_with_textures.find("striker_NML.png") != std::string::npos);
        CHECK(actual_with_textures.find("TEXTURE\t../../textures/") == std::string::npos);
        CHECK(fs::exists(cache_dir / "textures" / "striker_a_ALB.dds"));
        CHECK(fs::exists(cache_dir / "textures" / "striker_NML.png"));
        CHECK(fs::file_size(cache_dir / "textures" / "striker_a_ALB.dds") == 5592560);
        CHECK(fs::file_size(cache_dir / "textures" / "striker_NML.png") == 5197611);
        fs::remove_all(test_root, cleanup_ec);
    }

    // Rest pose must exactly reproduce the old mouth centre, and positive
    // pitch must raise the local forward (-Z) axis.
    const TruckModelInfo& info4 = truck_model_info(TruckModel::Striker4x4);
    const TurretPose rest = evaluate_turret_pose(info4, rig4, TurretAngles{0.0, 0.0});
    CHECK(near(rest.mouth_local.x, -0.01575));
    CHECK(near(rest.mouth_local.y, 3.57945));
    CHECK(near(rest.mouth_local.z, -5.0173));
    CHECK(near(rest.axis_local.x, 0.0));
    CHECK(near(rest.axis_local.y, 0.0));
    CHECK(near(rest.axis_local.z, -1.0));
    const TurretAngles left_high{0.0, 50.0};
    const TurretPose raised = evaluate_turret_pose(info4, rig4, left_high);
    CHECK(near(raised.axis_local.y, std::sin(50.0 * kDegToRad)));
    CHECK(near(raised.axis_local.z, -std::cos(50.0 * kDegToRad)));
    CHECK(raised.mouth_local.y > rest.mouth_local.y + 0.35);
    const double rest_radius =
        std::sqrt(std::pow(rest.mouth_local.x - rig4.pivot_x_m, 2) +
                  std::pow(rest.mouth_local.y - rig4.pivot_y_m, 2) +
                  std::pow(rest.mouth_local.z - rig4.pivot_z_m, 2));
    const double raised_radius =
        std::sqrt(std::pow(raised.mouth_local.x - rig4.pivot_x_m, 2) +
                  std::pow(raised.mouth_local.y - rig4.pivot_y_m, 2) +
                  std::pow(raised.mouth_local.z - rig4.pivot_z_m, 2));
    CHECK(near(rest_radius, raised_radius));
    const TurretPose turned = evaluate_turret_pose(info4, rig4, TurretAngles{20.0, 50.0});
    CHECK(turned.axis_local.x < 0.0);  // positive yaw turns left of the truck
    CHECK(near(std::sqrt(turned.axis_local.x * turned.axis_local.x +
                         turned.axis_local.y * turned.axis_local.y +
                         turned.axis_local.z * turned.axis_local.z),
               1.0));

    CHECK(near(turret_angles_for_aim(rig4, 90.0, 70.0, 45.0).yaw_deg, 20.0));
    CHECK(near(turret_angles_for_aim(rig4, 90.0, 70.0, 45.0).pitch_deg, 45.0));
    CHECK(near(turret_angles_for_aim(rig4, 350.0, 10.0, 30.0).yaw_deg, -20.0));
    CHECK(near(normalize_signed_deg(540.0), -180.0));

    // Solve the coupled aim for every model over the full allowed geometry
    // range, including the user's actual asymmetric trims.
    for (TruckModel model : {TruckModel::Striker4x4, TruckModel::Striker6x6,
                             TruckModel::Striker8x8}) {
        const TruckModelInfo& info = truck_model_info(model);
        const TurretRigSpec& rig = *truck_turret_rig(model);
        for (double span : {24.0, 50.0, 80.0, 90.0}) {
            for (double arc : {12.0, 24.0, 40.0}) {
                const GateLayout layout = compute_gate_layout(Vec2{0.0, 0.0}, 90.0, span);
                for (int side = 0; side < 2; ++side) {
                    const Vec2 position = side == 0 ? layout.left : layout.right;
                    const double heading =
                        side == 0 ? layout.left_heading_deg : layout.right_heading_deg;
                    const TruckWaterTuning tuning =
                        side == 0 ? TruckWaterTuning{1.0f, 2.5f, 1.0f, 1.0f}
                                  : TruckWaterTuning{1.0f, -2.0f, 1.0f, 1.0f};
                    const TurretAimSolution solution = solve_turret_aim(
                        info, rig, heading, position, 0.0, Vec2{0.0, 0.0}, arc, Vec3{}, tuning,
                        0.16);
                    CHECK(solution.valid);
                    CHECK(solution.converged);
                    CHECK(solution.iterations < 16);
                    CHECK(solution.angles.pitch_deg >= 5.0 && solution.angles.pitch_deg <= 88.0);
                    CHECK(std::isfinite(solution.aim.speed_mps) && solution.aim.speed_mps > 0.0);
                    CHECK(near(solution.angles.pitch_deg, solution.aim.elevation_deg, 2.0e-3));
                    CHECK(near(normalize_signed_deg(heading - solution.angles.yaw_deg),
                               normalize_signed_deg(solution.aim.heading_deg), 2.0e-3));
                    const TurretPose pose =
                        evaluate_turret_pose(info, rig, solution.angles);
                    CHECK(near(pose.mouth_local.x, solution.mouth_local.x));
                    CHECK(near(pose.mouth_local.y, solution.mouth_local.y));
                    CHECK(near(pose.mouth_local.z, solution.mouth_local.z));
                }
            }
        }
        // Wind-corrected headings must converge too; these cover head/tail,
        // crosswind, vertical air movement and the plugin's 18 m/s clamp.
        const Vec3 winds[] = {
            {12.0, 0.0, 0.0},   {-12.0, 0.0, 0.0},  {0.0, 0.0, 12.0},
            {0.0, 0.0, -12.0},  {18.0, 0.0, 0.0},   {-18.0, 0.0, 0.0},
            {0.0, 0.0, 18.0},   {0.0, 0.0, -18.0},  {8.0, 3.0, -10.0},
            {-11.0, -4.0, 9.0}, {0.0, 6.0, 0.0},    {0.0, -6.0, 0.0},
        };
        for (const Vec3& wind : winds) {
            const GateLayout layout = compute_gate_layout(Vec2{0.0, 0.0}, 90.0, 50.0);
            for (int side = 0; side < 2; ++side) {
                const Vec2 position = side == 0 ? layout.left : layout.right;
                const double heading =
                    side == 0 ? layout.left_heading_deg : layout.right_heading_deg;
                const TruckWaterTuning tuning =
                    side == 0 ? TruckWaterTuning{1.0f, 2.5f, 1.0f, 1.0f}
                              : TruckWaterTuning{1.0f, -2.0f, 1.0f, 1.0f};
                const TurretAimSolution solution = solve_turret_aim(
                    info, rig, heading, position, 0.0, Vec2{0.0, 0.0}, 24.0, wind, tuning, 0.16);
                CHECK(solution.valid);
                CHECK(solution.converged);
                CHECK(solution.iterations <= 32);
            }
        }
    }

    return g_failures;
}
