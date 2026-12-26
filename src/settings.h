#pragma once

#include "localization.h"
#include "truck_catalog.h"

#include <string>
#include <string_view>

namespace watergate {

struct TruckWaterTuning {
    float speed_scale = 1.0f;
    float elevation_offset_deg = 0.0f;
    float stream_scale = 1.0f;
    float mist_scale = 1.0f;
};

struct Settings {
    TruckModel truck_model = TruckModel::SmallFireTruck;
    float gate_span_m = 50.0f;
    float arc_height_m = 24.0f;
    int spray_intensity = 1;  // 0 light, 1 standard, 2 heavy
    float auto_stop_seconds = 0.0f;
    float pan_speed = 1.0f;
    float zoom_speed = 1.0f;
    float rainbow_strength = 1.0f;  // 0 disables the mist bow, 1 is full
    bool show_hints = true;
    LanguageSetting language = LanguageSetting::Auto;
    // Index 0 is the left truck (built-in asset 1), index 1 the right truck.
    TruckWaterTuning trucks[2];
};

constexpr float kMinGateSpanM = 24.0f;
constexpr float kMaxGateSpanM = 90.0f;
constexpr float kMinArcHeightM = 12.0f;
constexpr float kMaxArcHeightM = 40.0f;
constexpr float kMaxAutoStopSeconds = 300.0f;
constexpr float kMinSpeedScale = 0.35f;
constexpr float kMaxSpeedScale = 2.0f;
constexpr float kMinTruckSpeedScale = 0.50f;
constexpr float kMaxTruckSpeedScale = 1.50f;
constexpr float kMinTruckElevationOffsetDeg = -15.0f;
constexpr float kMaxTruckElevationOffsetDeg = 15.0f;
constexpr float kMinTruckFlowScale = 0.0f;
constexpr float kMaxTruckFlowScale = 2.0f;
constexpr float kMinRainbowStrength = 0.0f;
constexpr float kMaxRainbowStrength = 1.0f;
constexpr float kDefaultRainbowStrength = 1.0f;

Settings default_settings();
void clamp_settings(Settings& settings);

// Seed the settings editor from the live gate when one is placed. The planner
// can change span/arc after the last save, and saving unrelated options must
// not snap the live trucks back to an older default.
Settings settings_for_editor(const Settings& saved, bool gate_active, double gate_span_m,
                             double gate_arc_height_m);

// Returns true when at least one recognized key was seen. Unknown keys and
// malformed values are ignored so a partial file still yields usable settings.
bool parse_settings(std::string_view contents, Settings& in_out_settings);
std::string serialize_settings(const Settings& settings);

// Small helper shared by the config loader and the settings UI.
constexpr int kSprayIntensityCount = 3;

}  // namespace watergate
