#include "localization.h"
#include "settings.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::printf("test_localization_settings.cpp:%d: CHECK(%s) failed\n", line, expression);
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

bool near(float a, float b, float eps = 1.0e-4f) {
    return std::fabs(a - b) <= eps;
}

}  // namespace

int run_localization_settings_tests() {
    using namespace watergate;

    CHECK(resolve_language(LanguageSetting::Auto, kXPlaneLanguageChinese) == UiLanguage::Chinese);
    CHECK(resolve_language(LanguageSetting::Auto, 1) == UiLanguage::English);
    CHECK(resolve_language(LanguageSetting::Chinese, 1) == UiLanguage::Chinese);
    CHECK(resolve_language(LanguageSetting::English, kXPlaneLanguageChinese) == UiLanguage::English);

    CHECK(std::strcmp(text(UiText::ButtonConfirm, UiLanguage::Chinese), "确认放置") == 0);
    CHECK(std::strcmp(text(UiText::ButtonConfirm, UiLanguage::English), "Place Gate") == 0);
    CHECK(std::strcmp(text(UiText::PlannerStatsFmt, UiLanguage::Chinese),
                      "跨度 %.1f 米  ·  弧高 %.1f 米  ·  方向 %03.0f°") == 0);
    CHECK(std::strcmp(text(UiText::PlannerStatsFmt, UiLanguage::English),
                      "Span %.1f m  ·  Arc %.1f m  ·  Heading %03.0f°") == 0);
    CHECK(std::strcmp(text(UiText::SectionTruckModel, UiLanguage::Chinese), "消防车型") == 0);
    CHECK(std::strcmp(text(UiText::SectionTruckModel, UiLanguage::English),
                      "FIRE TRUCK MODEL") == 0);
    CHECK(std::strcmp(text(UiText::TruckModelSmall, UiLanguage::Chinese), "小型消防车") == 0);
    CHECK(std::strcmp(text(UiText::TruckModelSmall, UiLanguage::English), "Small fire truck") == 0);
    CHECK(std::strcmp(text(UiText::TruckModelStriker4x4, UiLanguage::Chinese), "Striker 4×4") == 0);
    CHECK(std::strcmp(text(UiText::TruckModelStriker6x6, UiLanguage::English), "Striker 6×6") == 0);
    CHECK(std::strcmp(text(UiText::TruckModelStriker8x8, UiLanguage::English), "Striker 8×8") == 0);

    Settings defaults = default_settings();
    CHECK(defaults.truck_model == TruckModel::SmallFireTruck);
    CHECK(near(defaults.gate_span_m, 50.0f));
    CHECK(near(defaults.arc_height_m, 24.0f));
    CHECK(defaults.spray_intensity == 1);
    CHECK(near(defaults.auto_stop_seconds, 0.0f));
    CHECK(near(defaults.rainbow_strength, 1.0f));
    CHECK(near(defaults.rainbow_strength, kDefaultRainbowStrength));
    CHECK(defaults.show_hints);
    CHECK(defaults.language == LanguageSetting::Auto);
    for (int side = 0; side < 2; ++side) {
        CHECK(near(defaults.trucks[side].speed_scale, 1.0f));
        CHECK(near(defaults.trucks[side].elevation_offset_deg, 0.0f));
        CHECK(near(defaults.trucks[side].stream_scale, 1.0f));
        CHECK(near(defaults.trucks[side].mist_scale, 1.0f));
    }

    Settings roundtrip;
    roundtrip.truck_model = TruckModel::Striker6x6;
    roundtrip.gate_span_m = 72.0f;
    roundtrip.arc_height_m = 31.0f;
    roundtrip.spray_intensity = 2;
    roundtrip.auto_stop_seconds = 45.0f;
    roundtrip.pan_speed = 1.35f;
    roundtrip.zoom_speed = 0.75f;
    roundtrip.show_hints = false;
    roundtrip.language = LanguageSetting::English;
    roundtrip.rainbow_strength = 0.55f;
    roundtrip.trucks[0] = TruckWaterTuning{1.25f, -6.5f, 0.70f, 1.60f};
    roundtrip.trucks[1] = TruckWaterTuning{0.75f, 8.0f, 1.80f, 0.40f};
    const std::string serialized = serialize_settings(roundtrip);
    CHECK(serialized.find("version=3\n") == 0);
    CHECK(serialized.find("truck_model=striker_6x6\n") != std::string::npos);
    Settings loaded;
    loaded.language = LanguageSetting::Auto;
    CHECK(parse_settings(serialized, loaded));
    CHECK(loaded.truck_model == TruckModel::Striker6x6);
    CHECK(near(loaded.gate_span_m, 72.0f));
    CHECK(near(loaded.arc_height_m, 31.0f));
    CHECK(loaded.spray_intensity == 2);
    CHECK(near(loaded.auto_stop_seconds, 45.0f));
    CHECK(near(loaded.pan_speed, 1.35f));
    CHECK(near(loaded.zoom_speed, 0.75f));
    CHECK(!loaded.show_hints);
    CHECK(loaded.language == LanguageSetting::English);
    CHECK(near(loaded.rainbow_strength, 0.55f));
    for (int side = 0; side < 2; ++side) {
        CHECK(near(loaded.trucks[side].speed_scale, roundtrip.trucks[side].speed_scale));
        CHECK(near(loaded.trucks[side].elevation_offset_deg,
                   roundtrip.trucks[side].elevation_offset_deg));
        CHECK(near(loaded.trucks[side].stream_scale, roundtrip.trucks[side].stream_scale));
        CHECK(near(loaded.trucks[side].mist_scale, roundtrip.trucks[side].mist_scale));
    }

    Settings clamped;
    clamped.truck_model = static_cast<TruckModel>(99);
    clamped.gate_span_m = 1000.0f;
    clamped.arc_height_m = -4.0f;
    clamped.spray_intensity = 99;
    clamped.auto_stop_seconds = -2.0f;
    clamped.pan_speed = 0.0f;
    clamped.zoom_speed = 10.0f;
    clamped.rainbow_strength = 2.0f;
    clamped.trucks[0].speed_scale = 0.01f;
    clamped.trucks[0].elevation_offset_deg = 50.0f;
    clamped.trucks[0].stream_scale = -1.0f;
    clamped.trucks[0].mist_scale = 9.0f;
    clamped.trucks[1].speed_scale = 9.0f;
    clamped.trucks[1].elevation_offset_deg = -50.0f;
    clamped.trucks[1].stream_scale = 9.0f;
    clamped.trucks[1].mist_scale = -1.0f;
    clamp_settings(clamped);
    CHECK(clamped.truck_model == TruckModel::SmallFireTruck);
    CHECK(near(clamped.gate_span_m, kMaxGateSpanM));
    CHECK(near(clamped.arc_height_m, kMinArcHeightM));
    CHECK(clamped.spray_intensity == kSprayIntensityCount - 1);
    CHECK(near(clamped.auto_stop_seconds, 0.0f));
    CHECK(near(clamped.pan_speed, kMinSpeedScale));
    CHECK(near(clamped.zoom_speed, kMaxSpeedScale));
    CHECK(near(clamped.rainbow_strength, kMaxRainbowStrength));
    CHECK(near(clamped.trucks[0].speed_scale, kMinTruckSpeedScale));
    CHECK(near(clamped.trucks[0].elevation_offset_deg, kMaxTruckElevationOffsetDeg));
    CHECK(near(clamped.trucks[0].stream_scale, kMinTruckFlowScale));
    CHECK(near(clamped.trucks[0].mist_scale, kMaxTruckFlowScale));
    CHECK(near(clamped.trucks[1].speed_scale, kMaxTruckSpeedScale));
    CHECK(near(clamped.trucks[1].elevation_offset_deg, kMinTruckElevationOffsetDeg));
    CHECK(near(clamped.trucks[1].stream_scale, kMaxTruckFlowScale));
    CHECK(near(clamped.trucks[1].mist_scale, kMinTruckFlowScale));

    Settings partial;
    CHECK(parse_settings("gate_span_m=not-a-number\nunknown=42\nlanguage=en\n", partial));
    CHECK(near(partial.gate_span_m, 50.0f));
    CHECK(partial.language == LanguageSetting::English);
    CHECK(partial.truck_model == TruckModel::SmallFireTruck);
    CHECK(!parse_settings("unknown=42\n", partial));

    Settings selected = default_settings();
    CHECK(parse_settings("truck_model=striker_8x8\n", selected));
    CHECK(selected.truck_model == TruckModel::Striker8x8);
    CHECK(!parse_settings("truck_model=striker_8x8_hret\n", selected));
    CHECK(selected.truck_model == TruckModel::Striker8x8);
    Settings invalid_model = default_settings();
    CHECK(!parse_settings("truck_model=not-a-model\n", invalid_model));
    CHECK(invalid_model.truck_model == TruckModel::SmallFireTruck);

    // A v1 file without the newer tuning keys loads with neutral per-truck
    // trims instead of losing the old settings.
    Settings legacy = default_settings();
    CHECK(parse_settings("version=1\ngate_span_m=64\narc_height_m=22\nspray_intensity=2\n"
                         "language=en\n",
                         legacy));
    CHECK(near(legacy.gate_span_m, 64.0f));
    CHECK(near(legacy.arc_height_m, 22.0f));
    CHECK(legacy.spray_intensity == 2);
    CHECK(legacy.truck_model == TruckModel::SmallFireTruck);
    CHECK(near(legacy.rainbow_strength, kDefaultRainbowStrength));
    CHECK(near(legacy.trucks[0].speed_scale, 1.0f));
    CHECK(near(legacy.trucks[1].elevation_offset_deg, 0.0f));

    // Regression: a live gate whose span was changed in the planner must not
    // snap back to the saved default when an unrelated setting is saved.
    Settings saved_defaults = default_settings();
    saved_defaults.gate_span_m = 50.0f;
    saved_defaults.auto_stop_seconds = 0.0f;
    const Settings edit_with_gate = settings_for_editor(saved_defaults, true, 76.0, 24.0);
    CHECK(near(edit_with_gate.gate_span_m, 76.0f));
    CHECK(near(edit_with_gate.arc_height_m, 24.0f));
    CHECK(near(saved_defaults.gate_span_m, 50.0f));  // seeding must not mutate saved data
    const Settings edit_without_gate = settings_for_editor(saved_defaults, false, 76.0, 24.0);
    CHECK(near(edit_without_gate.gate_span_m, 50.0f));
    const Settings edit_clamped = settings_for_editor(saved_defaults, true, 150.0, 1.0);
    CHECK(near(edit_clamped.gate_span_m, kMaxGateSpanM));
    CHECK(near(edit_clamped.arc_height_m, kMinArcHeightM));

    return g_failures;
}
