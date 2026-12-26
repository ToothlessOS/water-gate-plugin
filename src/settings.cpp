#include "settings.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace watergate {
namespace {

std::string trim(std::string_view value) {
    size_t first = 0;
    while (first < value.size() &&
           (value[first] == ' ' || value[first] == '\t' || value[first] == '\r')) {
        ++first;
    }
    size_t last = value.size();
    while (last > first &&
           (value[last - 1] == ' ' || value[last - 1] == '\t' || value[last - 1] == '\r')) {
        --last;
    }
    return std::string(value.substr(first, last - first));
}

bool parse_float(std::string_view value, float& out) {
    const std::string s = trim(value);
    if (s.empty()) {
        return false;
    }
    errno = 0;
    char* end = nullptr;
    const float parsed = std::strtof(s.c_str(), &end);
    if (errno != 0 || end == s.c_str() || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    out = parsed;
    return true;
}

bool parse_bool(std::string_view value, bool& out) {
    const std::string s = trim(value);
    if (s == "1" || s == "true" || s == "yes" || s == "on") {
        out = true;
        return true;
    }
    if (s == "0" || s == "false" || s == "no" || s == "off") {
        out = false;
        return true;
    }
    return false;
}

}  // namespace

Settings default_settings() {
    return Settings{};
}

void clamp_settings(Settings& s) {
    const int model_index = static_cast<int>(s.truck_model);
    if (model_index < 0 || model_index >= kTruckModelCount) {
        s.truck_model = TruckModel::SmallFireTruck;
    }
    if (!std::isfinite(s.gate_span_m)) s.gate_span_m = 50.0f;
    if (!std::isfinite(s.arc_height_m)) s.arc_height_m = 24.0f;
    if (!std::isfinite(s.auto_stop_seconds)) s.auto_stop_seconds = 0.0f;
    if (!std::isfinite(s.pan_speed)) s.pan_speed = 1.0f;
    if (!std::isfinite(s.zoom_speed)) s.zoom_speed = 1.0f;
    if (!std::isfinite(s.rainbow_strength)) s.rainbow_strength = kDefaultRainbowStrength;

    s.gate_span_m = std::clamp(s.gate_span_m, kMinGateSpanM, kMaxGateSpanM);
    s.arc_height_m = std::clamp(s.arc_height_m, kMinArcHeightM, kMaxArcHeightM);
    s.spray_intensity = std::clamp(s.spray_intensity, 0, kSprayIntensityCount - 1);
    s.auto_stop_seconds = std::clamp(s.auto_stop_seconds, 0.0f, kMaxAutoStopSeconds);
    s.pan_speed = std::clamp(s.pan_speed, kMinSpeedScale, kMaxSpeedScale);
    s.zoom_speed = std::clamp(s.zoom_speed, kMinSpeedScale, kMaxSpeedScale);
    s.rainbow_strength = std::clamp(s.rainbow_strength, kMinRainbowStrength, kMaxRainbowStrength);
    for (TruckWaterTuning& truck : s.trucks) {
        if (!std::isfinite(truck.speed_scale)) truck.speed_scale = 1.0f;
        if (!std::isfinite(truck.elevation_offset_deg)) truck.elevation_offset_deg = 0.0f;
        if (!std::isfinite(truck.stream_scale)) truck.stream_scale = 1.0f;
        if (!std::isfinite(truck.mist_scale)) truck.mist_scale = 1.0f;
        truck.speed_scale = std::clamp(truck.speed_scale, kMinTruckSpeedScale, kMaxTruckSpeedScale);
        truck.elevation_offset_deg = std::clamp(
            truck.elevation_offset_deg, kMinTruckElevationOffsetDeg, kMaxTruckElevationOffsetDeg);
        truck.stream_scale = std::clamp(truck.stream_scale, kMinTruckFlowScale, kMaxTruckFlowScale);
        truck.mist_scale = std::clamp(truck.mist_scale, kMinTruckFlowScale, kMaxTruckFlowScale);
    }
}

Settings settings_for_editor(const Settings& saved, bool gate_active, double gate_span_m,
                             double gate_arc_height_m) {
    Settings edit = saved;
    if (gate_active) {
        edit.gate_span_m = static_cast<float>(gate_span_m);
        edit.arc_height_m = static_cast<float>(gate_arc_height_m);
    }
    clamp_settings(edit);
    return edit;
}

bool parse_settings(std::string_view contents, Settings& in_out_settings) {
    bool saw_key = false;
    size_t pos = 0;
    while (pos <= contents.size()) {
        size_t end = contents.find('\n', pos);
        if (end == std::string_view::npos) end = contents.size();
        std::string line = trim(contents.substr(pos, end - pos));
        pos = end + 1;
        if (line.empty() || line[0] == '#' || line[0] == ';' || line[0] == '[') {
            continue;
        }
        const size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string key = trim(std::string_view(line).substr(0, equals));
        const std::string value = trim(std::string_view(line).substr(equals + 1));
        if (key.empty() || value.empty()) continue;

        bool recognized = true;
        if (key == "version") {
            // Reserved for a future migration.
        } else if (key == "truck_model") {
            TruckModel parsed = TruckModel::SmallFireTruck;
            if (parse_truck_model(value, parsed)) {
                in_out_settings.truck_model = parsed;
            } else {
                recognized = false;
            }
        } else if (key == "gate_span_m") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.gate_span_m = parsed;
        } else if (key == "arc_height_m") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.arc_height_m = parsed;
        } else if (key == "spray_intensity") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.spray_intensity = static_cast<int>(parsed);
        } else if (key == "auto_stop_seconds") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.auto_stop_seconds = parsed;
        } else if (key == "pan_speed") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.pan_speed = parsed;
        } else if (key == "zoom_speed") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.zoom_speed = parsed;
        } else if (key == "rainbow_strength") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.rainbow_strength = parsed;
        } else if (key == "left_truck_speed_scale") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.trucks[0].speed_scale = parsed;
        } else if (key == "left_truck_elevation_offset_deg") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.trucks[0].elevation_offset_deg = parsed;
        } else if (key == "left_truck_stream_scale") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.trucks[0].stream_scale = parsed;
        } else if (key == "left_truck_mist_scale") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.trucks[0].mist_scale = parsed;
        } else if (key == "right_truck_speed_scale") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.trucks[1].speed_scale = parsed;
        } else if (key == "right_truck_elevation_offset_deg") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.trucks[1].elevation_offset_deg = parsed;
        } else if (key == "right_truck_stream_scale") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.trucks[1].stream_scale = parsed;
        } else if (key == "right_truck_mist_scale") {
            float parsed = 0.0f;
            if (parse_float(value, parsed)) in_out_settings.trucks[1].mist_scale = parsed;
        } else if (key == "show_hints") {
            bool parsed = true;
            if (parse_bool(value, parsed)) in_out_settings.show_hints = parsed;
        } else if (key == "language") {
            if (value == "auto") {
                in_out_settings.language = LanguageSetting::Auto;
            } else if (value == "zh" || value == "zh-CN" || value == "chinese") {
                in_out_settings.language = LanguageSetting::Chinese;
            } else if (value == "en" || value == "english") {
                in_out_settings.language = LanguageSetting::English;
            } else {
                recognized = false;
            }
        } else {
            recognized = false;
        }
        if (recognized) {
            saw_key = true;
        }
    }
    clamp_settings(in_out_settings);
    return saw_key;
}

std::string serialize_settings(const Settings& settings) {
    Settings s = settings;
    clamp_settings(s);
    const char* language = "auto";
    switch (s.language) {
        case LanguageSetting::Chinese:
            language = "zh";
            break;
        case LanguageSetting::English:
            language = "en";
            break;
        case LanguageSetting::Auto:
        default:
            language = "auto";
            break;
    }

    std::ostringstream out;
    out << "version=3\n";
    out << "truck_model=" << truck_model_info(s.truck_model).key << "\n";
    out << "gate_span_m=" << s.gate_span_m << "\n";
    out << "arc_height_m=" << s.arc_height_m << "\n";
    out << "spray_intensity=" << s.spray_intensity << "\n";
    out << "auto_stop_seconds=" << s.auto_stop_seconds << "\n";
    out << "pan_speed=" << s.pan_speed << "\n";
    out << "zoom_speed=" << s.zoom_speed << "\n";
    out << "rainbow_strength=" << s.rainbow_strength << "\n";
    static const char* const kTruckPrefixes[2] = {"left_truck", "right_truck"};
    for (int i = 0; i < 2; ++i) {
        const TruckWaterTuning& truck = s.trucks[i];
        out << kTruckPrefixes[i] << "_speed_scale=" << truck.speed_scale << "\n";
        out << kTruckPrefixes[i]
            << "_elevation_offset_deg=" << truck.elevation_offset_deg << "\n";
        out << kTruckPrefixes[i] << "_stream_scale=" << truck.stream_scale << "\n";
        out << kTruckPrefixes[i] << "_mist_scale=" << truck.mist_scale << "\n";
    }
    out << "show_hints=" << (s.show_hints ? 1 : 0) << "\n";
    out << "language=" << language << "\n";
    return out.str();
}

}  // namespace watergate
