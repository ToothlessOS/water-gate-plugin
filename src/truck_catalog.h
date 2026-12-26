#pragma once

#include <array>
#include <string_view>

namespace watergate {

// Stored in Settings and written to WaterGate.cfg by key, never by numeric value.
enum class TruckModel : int {
    SmallFireTruck = 0,
    Striker4x4 = 1,
    Striker6x6 = 2,
    Striker8x8 = 3,
};

constexpr int kTruckModelCount = 4;

// Each option is a matched pair of X-Plane's built-in fire department models.
// Asset #1 is the yellow-green truck shown on the left; asset #2 is the red
// truck shown on the right. This is intentionally independent of the Water
// Gate left/right water-tuning identities, which remain keyed by side.
//
// Nozzle offsets are relative to the scenery OBJ origin in the truck's frame:
//   forward: along the truck's nose, toward the gate centre
//   lateral: toward the truck's right
//   height:  above the terrain probe used for that truck
// The small truck keeps the already accepted emitter position. The three
// non-HRET Strikers use the centre of the main roof monitor's front opening.
struct TruckModelInfo {
    TruckModel model;
    const char* key;
    const char* left_asset;
    const char* right_asset;
    float nozzle_forward_m;
    float nozzle_lateral_m;
    float nozzle_height_m;
    float body_length_m;
};

// Horizontal displacement from the truck origin to its water nozzle for a
// clockwise-from-north heading, in X-Plane local metres (x east, z south).
struct TruckNozzleOffset {
    double x = 0.0;
    double z = 0.0;
};

const std::array<TruckModelInfo, kTruckModelCount>& truck_model_catalog();
const TruckModelInfo& truck_model_info(TruckModel model);
int truck_model_index(TruckModel model);
bool parse_truck_model(std::string_view value, TruckModel& out_model);
TruckNozzleOffset truck_nozzle_offset(const TruckModelInfo& info, double heading_deg);

}  // namespace watergate
