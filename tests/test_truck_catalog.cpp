#include "gate_math.h"
#include "truck_catalog.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::printf("test_truck_catalog.cpp:%d: CHECK(%s) failed\n", line, expression);
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

bool near(float a, float b, float eps = 1.0e-4f) {
    return std::fabs(a - b) <= eps;
}

}  // namespace

int run_truck_catalog_tests() {
    using namespace watergate;

    const auto& catalog = truck_model_catalog();
    CHECK(catalog.size() == static_cast<std::size_t>(kTruckModelCount));
    CHECK(kTruckModelCount == 4);

    std::set<std::string> keys;
    std::set<std::string> assets;
    for (int i = 0; i < kTruckModelCount; ++i) {
        const TruckModelInfo& info = catalog[static_cast<std::size_t>(i)];
        CHECK(static_cast<int>(info.model) == i);
        CHECK(info.key != nullptr && info.key[0] != '\0');
        keys.insert(info.key);
        CHECK(info.left_asset != nullptr);
        CHECK(info.right_asset != nullptr);
        assets.insert(info.left_asset);
        assets.insert(info.right_asset);
        CHECK(truck_model_index(info.model) == i);
        CHECK(&truck_model_info(info.model) == &info);
    }
    CHECK(keys.size() == 4);
    CHECK(assets.size() == 8);

    // Keep the existing green left / red right arrangement for every model.
    CHECK(std::strcmp(catalog[0].key, "small") == 0);
    CHECK(std::strcmp(catalog[0].left_asset, "fire_truck_small_1.obj") == 0);
    CHECK(std::strcmp(catalog[0].right_asset, "fire_truck_small_2.obj") == 0);
    CHECK(std::strcmp(catalog[1].key, "striker_4x4") == 0);
    CHECK(std::strcmp(catalog[1].left_asset, "striker_4x4_1.obj") == 0);
    CHECK(std::strcmp(catalog[1].right_asset, "striker_4x4_2.obj") == 0);
    CHECK(std::strcmp(catalog[2].key, "striker_6x6") == 0);
    CHECK(std::strcmp(catalog[2].left_asset, "striker_6x6_1.obj") == 0);
    CHECK(std::strcmp(catalog[2].right_asset, "striker_6x6_2.obj") == 0);
    CHECK(std::strcmp(catalog[3].key, "striker_8x8") == 0);
    CHECK(std::strcmp(catalog[3].left_asset, "striker_8x8_1.obj") == 0);
    CHECK(std::strcmp(catalog[3].right_asset, "striker_8x8_2.obj") == 0);
    for (const TruckModelInfo& info : catalog) {
        const std::size_t left_length = std::strlen(info.left_asset);
        const std::size_t right_length = std::strlen(info.right_asset);
        CHECK(left_length > 4 && std::strcmp(info.left_asset + left_length - 4, ".obj") == 0);
        CHECK(right_length > 4 && std::strcmp(info.right_asset + right_length - 4, ".obj") == 0);
        CHECK(info.left_asset[left_length - 5] == '1');
        CHECK(info.right_asset[right_length - 5] == '2');
    }

    // Do not regress the already accepted small-truck emitter position.
    CHECK(near(catalog[0].nozzle_forward_m, 0.25f));
    CHECK(near(catalog[0].nozzle_lateral_m, 0.0f));
    CHECK(near(catalog[0].nozzle_height_m, 2.70f));

    // Standard-turret Striker roofs: centre of the main roof monitor opening.
    // 4x4 and 6x6 share the cab; the 8x8 cab sits 1.6 m further forward.
    for (int i = 1; i <= 2; ++i) {
        CHECK(near(catalog[i].nozzle_forward_m, 5.0173f));
        CHECK(near(catalog[i].nozzle_lateral_m, -0.01575f));
        CHECK(near(catalog[i].nozzle_height_m, 3.57945f));
    }
    CHECK(near(catalog[3].nozzle_forward_m, 6.6173f));
    CHECK(near(catalog[3].nozzle_lateral_m, -0.01575f));
    CHECK(near(catalog[3].nozzle_height_m, 3.57945f));

    // North-facing trucks point along local -Z; heading 90 points east (+X).
    // Lateral offsets follow each truck's own right side.
    const TruckNozzleOffset small_north = truck_nozzle_offset(catalog[0], 0.0);
    CHECK(std::fabs(small_north.x) < 1.0e-6);
    CHECK(std::fabs(small_north.z + 0.25) < 1.0e-6);
    const TruckNozzleOffset small_west = truck_nozzle_offset(catalog[0], 270.0);
    CHECK(std::fabs(small_west.x + 0.25) < 1.0e-6);
    CHECK(std::fabs(small_west.z) < 1.0e-6);
    const TruckNozzleOffset striker_east = truck_nozzle_offset(catalog[1], 90.0);
    CHECK(std::fabs(striker_east.x - 5.0173) < 1.0e-5);
    CHECK(std::fabs(striker_east.z + 0.01575) < 1.0e-6);
    const TruckNozzleOffset striker_west = truck_nozzle_offset(catalog[1], 270.0);
    CHECK(std::fabs(striker_west.x + 5.0173) < 1.0e-5);
    CHECK(std::fabs(striker_west.z - 0.01575) < 1.0e-6);

    // Every allowed span/arc combination must still produce a valid auto-aim
    // from each model's own nozzle in still air. This catches an anchor that
    // accidentally moves past the centre or above the requested apex.
    for (const TruckModelInfo& info : catalog) {
        for (double span : {24.0, 50.0, 90.0}) {
            for (double arc : {12.0, 24.0, 40.0}) {
                const GateLayout layout =
                    compute_gate_layout(Vec2{0.0, 0.0}, 90.0, span);
                for (int side = 0; side < 2; ++side) {
                    const Vec2 position = side == 0 ? layout.left : layout.right;
                    const double heading =
                        side == 0 ? layout.left_heading_deg : layout.right_heading_deg;
                    const TruckNozzleOffset offset = truck_nozzle_offset(info, heading);
                    const double nozzle_x = position.x + offset.x;
                    const double nozzle_z = position.z + offset.z;
                    const double rise =
                        arc - static_cast<double>(info.nozzle_height_m);
                    const WindAim aim =
                        drag_apex_aim(Vec3{-nozzle_x, rise, -nozzle_z}, Vec3{}, 0.16);
                    CHECK(rise > 0.0);
                    CHECK(aim.speed_mps > 0.0 && std::isfinite(aim.speed_mps));
                    CHECK(aim.elevation_deg >= 5.0 && aim.elevation_deg <= 88.0);
                    CHECK(std::isfinite(aim.time_to_apex_s) && aim.time_to_apex_s > 0.0);
                }
            }
        }
    }

    for (const TruckModelInfo& info : catalog) {
        TruckModel parsed = TruckModel::SmallFireTruck;
        if (info.model == TruckModel::SmallFireTruck) parsed = TruckModel::Striker8x8;
        CHECK(parse_truck_model(info.key, parsed));
        CHECK(parsed == info.model);
    }
    TruckModel untouched = TruckModel::Striker6x6;
    CHECK(!parse_truck_model("striker_4x4_hret", untouched));
    CHECK(!parse_truck_model("STRIKER_4X4", untouched));
    CHECK(untouched == TruckModel::Striker6x6);

    const TruckModel invalid = static_cast<TruckModel>(99);
    CHECK(truck_model_index(invalid) == 0);
    CHECK(truck_model_info(invalid).model == TruckModel::SmallFireTruck);

    return g_failures;
}
