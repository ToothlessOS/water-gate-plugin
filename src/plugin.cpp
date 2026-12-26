#include "XPLMCamera.h"
#include "XPLMDataAccess.h"
#include "XPLMDisplay.h"
#include "XPLMGraphics.h"
#include "XPLMInstance.h"
#include "XPLMMenus.h"
#include "XPLMPanelGraphics.h"
#include "XPLMPlugin.h"
#include "XPLMProcessing.h"
#include "XPLMScenery.h"
#include "XPLMUtilities.h"

#include "bow_math.h"
#include "gate_math.h"
#include "localization.h"
#include "settings.h"
#include "truck_turret.h"
#include "ui_layout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

namespace fs = std::filesystem;
using namespace watergate;

constexpr double kMinCameraHeightM = 22.0;
constexpr double kMaxCameraHeightM = 220.0;
constexpr float kEmitterCoreRates[3] = {380.0f, 700.0f, 1100.0f};
// Mist particles now live longer (they are born at the nozzle with the core,
// then reveal themselves around the crown), so the visible mass needs a
// higher emission rate than the old separate crown emitter.
constexpr float kEmitterMistRates[3] = {90.0f, 150.0f, 220.0f};
constexpr float kEmitterBreakupRates[3] = {260.0f, 460.0f, 720.0f};
// Must match DRAG_CURVE in tools/generate_particles.py / water_gate.pss.
constexpr double kJetDragPerSecond = 0.16;
// Must match JET_LIFE_MULTIPLIER / JET_LIFE_PADDING_S in the generator.
constexpr double kJetLifeMultiplier = 1.08;
constexpr double kJetLifePaddingS = 0.05;
constexpr double kBreakupLifeMultiplier = 2.05;
constexpr double kMistLifeMultiplier = 2.25;
constexpr double kMaxWindSpeedMps = 18.0;
constexpr float kSettingsLogicalW = 760.0f;
constexpr float kSettingsLogicalH = 1256.0f;
constexpr float kSettingsLowerBlockShift = 86.0f;
constexpr float kDragThresholdPx = 5.0f;
constexpr char kPluginVersion[] = "1.1.0";

const char* const kSpraySpeedDref = "watergate/spray/speed_mps";
const char* const kSprayElevationDref = "watergate/spray/elevation_deg";
const char* const kSprayCoreDref = "watergate/spray/core_rate";
const char* const kSprayMistDref = "watergate/spray/mist_rate";
const char* const kSprayJetTtlDref = "watergate/spray/jet_ttl_s";
const char* const kSprayBreakupDref = "watergate/spray/breakup_rate";
const char* const kBowStrengthDref = "watergate/bow/strength";
const char* const kBowSizeDref = "watergate/bow/size_m";
const char* const kBowRadianceDref = "watergate/bow/radiance";
constexpr int kCustomDatarefCount = 11;

// --------------------------------------------------------------------------
// Small utilities and logging
// --------------------------------------------------------------------------

void log_v(const char* level, const char* fmt, ...) {
    char message[1024] = {};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);
    char line[1152] = {};
    std::snprintf(line, sizeof(line), "[WaterGate] %s %s\n", level, message);
    XPLMDebugString(line);
}

#define WG_INFO(...) log_v("INFO", __VA_ARGS__)
#define WG_WARN(...) log_v("WARN", __VA_ARGS__)
#define WG_ERROR(...) log_v("ERROR", __VA_ARGS__)

std::string format_text(const char* fmt, ...) {
    char buffer[512] = {};
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    return std::string(buffer);
}

std::string path_utf8(const fs::path& path) {
    return path.u8string();
}

uint32_t rgba(float r, float g, float b, float a = 1.0f) {
    return XPLMMakeColor(r, g, b, a);
}

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    bool contains(float px, float py) const {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

// --------------------------------------------------------------------------
// Persistent state
// --------------------------------------------------------------------------

int g_host_language = 1;
bool g_enabled = false;

fs::path g_xplane_root;
fs::path g_plugin_root;
fs::path g_emitter_path;
fs::path g_bow_emitter_path;
fs::path g_settings_path;

Settings g_settings;
Settings g_edit_settings;

XPLMFlightLoopID g_flight_loop = nullptr;
XPLMProbeRef g_probe = nullptr;
XPLMFontHandle g_font = nullptr;

XPLMDataRef g_custom_drs[kCustomDatarefCount] = {};
XPLMDataRef g_dr_local_x = nullptr;
XPLMDataRef g_dr_local_y = nullptr;
XPLMDataRef g_dr_local_z = nullptr;
XPLMDataRef g_dr_psi = nullptr;
XPLMDataRef g_dr_hfov = nullptr;
XPLMDataRef g_dr_vfov = nullptr;
XPLMDataRef g_dr_wind_x = nullptr;
XPLMDataRef g_dr_wind_y = nullptr;
XPLMDataRef g_dr_wind_z = nullptr;
XPLMDataRef g_dr_sun_pitch = nullptr;

XPLMMenuID g_plugins_menu = nullptr;
XPLMMenuID g_menu = nullptr;
int g_menu_container = -1;
int g_menu_indices[4] = {-1, -1, -1, -1};

enum MenuAction : intptr_t {
    kActionPlace = 1,
    kActionRemove = 2,
    kActionSpray = 3,
    kActionSettings = 4,
};

XPLMObjectRef g_emitter_obj = nullptr;
XPLMObjectRef g_bow_obj = nullptr;
bool g_emitter_assets_attempted = false;
bool g_emitter_assets_ok = false;

struct TruckPair {
    XPLMInstanceRef left = nullptr;
    XPLMInstanceRef right = nullptr;
    bool turret_animated = false;
};

// Each built-in truck family is loaded lazily and kept until plugin teardown.
// Keeping the pair cached makes switching back to an earlier model free of
// disk/texture reloads; instance lifetime remains owned by the gate/planner.
struct TruckAssets {
    XPLMObjectRef left = nullptr;
    XPLMObjectRef right = nullptr;
    bool attempted = false;
    bool ok = false;
    bool turret_animated = false;
};

std::array<TruckAssets, kTruckModelCount> g_truck_assets = {};

struct TurretMotionState {
    double current_yaw_deg = 0.0;
    double current_pitch_deg = 0.0;
    double target_yaw_deg = 0.0;
    double target_pitch_deg = 0.0;
};

struct GateState {
    bool active = false;
    bool spraying = false;
    double center_lat = 0.0;
    double center_lon = 0.0;
    double center_alt = 0.0;
    double gate_yaw = 0.0;
    double span = 50.0;
    double arc_height = 24.0;
    double spray_started_at = 0.0;
    TruckPair trucks;
    TruckPair emitters;
    XPLMInstanceRef bow = nullptr;
    Vec3 aim_wind_mps;
    double aim_logged_at = -1000.0;
    float bow_mist_presence = 0.0f;
    Vec3 bow_anchor_local;
    bool bow_anchor_valid = false;
    BowVisual bow_last_logged;
    Vec3 bow_anchor_logged;
    double bow_logged_at = -1000.0;
    bool bow_log_initialized = false;
    TurretMotionState turret[2];
    bool turret_motion_initialized = false;
};

struct PlannerState {
    bool active = false;
    bool camera_owned = false;
    int pending = 0;  // 0 none, 1 confirm, 2 cancel
    double target_x = 0.0;
    double target_z = 0.0;
    double target_ground_y = 0.0;
    double camera_height = 60.0;
    double camera_yaw = 0.0;
    double gate_yaw = 90.0;
    double span = 50.0;
    double arc_height = 24.0;
    double place_x = 0.0;
    double place_z = 0.0;
    double place_ground_y = 0.0;
    bool place_valid = false;
    bool drag_candidate = false;
    bool dragging = false;
    int down_x = 0;
    int down_y = 0;
    int last_x = 0;
    int last_y = 0;
    bool key_w = false;
    bool key_a = false;
    bool key_s = false;
    bool key_d = false;
    bool key_up = false;
    bool key_down = false;
    bool key_left = false;
    bool key_right = false;
    TruckPair preview;
};

struct NoticeState {
    XPLMWindowID window = nullptr;
    std::string message;
    double expires_at = 0.0;
    bool error = false;
    float font_px = 15.0f;
};

GateState g_gate;
PlannerState g_planner;
NoticeState g_notice;

XPLMWindowID g_settings_window = nullptr;
bool g_settings_open = false;
bool g_settings_close_requested = false;
bool g_settings_title_dragging = false;
int g_settings_title_offset_x = 0;
int g_settings_title_offset_y = 0;
int g_settings_drag_slider = -1;

XPLMWindowID g_planner_window = nullptr;
bool g_key_sniffer_registered = false;

// --------------------------------------------------------------------------
// Forward declarations
// --------------------------------------------------------------------------

void update_menu_state();
void wake_flight_loop();
void close_settings_window();
void finish_planning(int pending);
void remove_gate(bool announce);
void toggle_spray();
void open_settings_window();
void start_planning();
void destroy_notice();
void show_notice_text(const std::string& message, bool error, double seconds);
void show_notice(UiText key, bool error);
void apply_gate_settings_now();
bool ensure_truck_assets(TruckModel model);
bool ensure_emitter_assets();
bool create_truck_pair(TruckModel model, TruckPair& pair);
bool create_emitter_pair(TruckPair& pair);
bool create_bow_instance(XPLMInstanceRef& instance);
void destroy_truck_pair(TruckPair& pair);
void destroy_emitter_pair(TruckPair& pair);
void destroy_spray_instances(GateState& gate);
void set_truck_pair(TruckPair& pair, Vec2 centre, double fallback_ground, double gate_heading,
                    double span);
void update_gate_instances(bool log_aim = false);
void update_bow_effect();
void update_planner_frame(float elapsed_seconds);

// --------------------------------------------------------------------------
// Data access and paths
// --------------------------------------------------------------------------

float custom_dataref_getter(void*) {
    return 0.0f;
}

bool initialize_paths() {
    char system_path[1024] = {};
    XPLMGetSystemPath(system_path);
    g_xplane_root = fs::u8path(system_path);

    char plugin_file[512] = {};
    XPLMGetPluginInfo(XPLMGetMyID(), nullptr, plugin_file, nullptr, nullptr);
    if (plugin_file[0] != '\0') {
        const fs::path file_path = fs::u8path(plugin_file);
        g_plugin_root = file_path.parent_path().parent_path();
    } else {
        g_plugin_root = g_xplane_root / "Resources" / "plugins" / "WaterGate";
    }

    g_emitter_path = g_plugin_root / "resources" / "particles" / "water_gate_emitter.obj";
    g_bow_emitter_path =
        g_plugin_root / "resources" / "particles" / "water_gate_rainbow.obj";
    g_settings_path = g_xplane_root / "Output" / "preferences" / "WaterGate.cfg";
    return true;
}

bool probe_ground(double x, double z, double& out_y) {
    if (g_probe == nullptr) return false;
    XPLMProbeInfo_t info = {};
    info.structSize = sizeof(info);
    const XPLMProbeResult result =
        XPLMProbeTerrainXYZ(g_probe, static_cast<float>(x), 0.0f, static_cast<float>(z), &info);
    if (result != xplm_ProbeHitTerrain) return false;
    out_y = static_cast<double>(info.locationY);
    return true;
}

void load_settings_file() {
    g_settings = default_settings();
    std::ifstream in(g_settings_path, std::ios::binary);
    if (!in) {
        WG_INFO("No saved settings yet; using defaults.");
        return;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    const std::string contents = buffer.str();
    if (!parse_settings(contents, g_settings)) {
        WG_WARN("Settings file had no recognized keys; using defaults.");
        g_settings = default_settings();
    }
    clamp_settings(g_settings);
    WG_INFO("Loaded settings from %s", path_utf8(g_settings_path).c_str());
}

bool save_settings_file(const Settings& settings) {
    std::error_code ec;
    fs::create_directories(g_settings_path.parent_path(), ec);
    std::ofstream out(g_settings_path, std::ios::binary | std::ios::trunc);
    if (!out) {
        WG_ERROR("Could not open settings path for writing: %s", path_utf8(g_settings_path).c_str());
        return false;
    }
    out << serialize_settings(settings);
    out.flush();
    if (!out.good()) {
        WG_ERROR("Could not write settings path: %s", path_utf8(g_settings_path).c_str());
        return false;
    }
    return true;
}

// --------------------------------------------------------------------------
// Drawing helpers (all coordinates are local boxels, origin bottom-left)
// --------------------------------------------------------------------------

struct Canvas {
    XPLMFontHandle font = nullptr;
    float ox = 0.0f;
    float oy = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    float measure(float px, const std::string& value) const {
        if (font == nullptr || value.empty()) return 0.0f;
        return XPLMFontMeasureString(font, px, value.c_str());
    }

    void rect(float x, float y, float rw, float rh, uint32_t color) const {
        if (rw <= 0.0f || rh <= 0.0f) return;
        XPLMVertex_t vertices[4] = {
            {ox + x, oy + y},
            {ox + x + rw, oy + y},
            {ox + x + rw, oy + y + rh},
            {ox + x, oy + y + rh},
        };
        XPLMPolygon(color, vertices, 4);
    }

    void outline(float x, float y, float rw, float rh, float thickness, uint32_t color) const {
        rect(x, y, rw, thickness, color);
        rect(x, y + rh - thickness, rw, thickness, color);
        rect(x, y, thickness, rh, color);
        rect(x + rw - thickness, y, thickness, rh, color);
    }

    void line(float x1, float y1, float x2, float y2, float thickness, uint32_t color) const {
        XPLMVertex_t vertices[2] = {{ox + x1, oy + y1}, {ox + x2, oy + y2}};
        XPLMLinesWithWidth(color, thickness, vertices, 2);
    }

    void circle(float cx, float cy, float radius, uint32_t color) const {
        if (radius <= 0.0f) return;
        constexpr int kSegments = 28;
        XPLMVertex_t vertices[kSegments] = {};
        for (int i = 0; i < kSegments; ++i) {
            const float angle = static_cast<float>(i) * 2.0f * static_cast<float>(kPi) /
                                static_cast<float>(kSegments);
            vertices[i] = {ox + cx + std::cos(angle) * radius, oy + cy + std::sin(angle) * radius};
        }
        XPLMPolygon(color, vertices, kSegments);
    }

    void ring(float cx, float cy, float radius, float thickness, uint32_t color) const {
        if (radius <= 0.0f) return;
        constexpr int kSegments = 36;
        XPLMVertex_t vertices[kSegments] = {};
        for (int i = 0; i < kSegments; ++i) {
            const float angle = static_cast<float>(i) * 2.0f * static_cast<float>(kPi) /
                                static_cast<float>(kSegments);
            vertices[i] = {ox + cx + std::cos(angle) * radius, oy + cy + std::sin(angle) * radius};
        }
        XPLMLineLoopWithWidth(color, thickness, vertices, kSegments);
    }

    void text(float x, float baseline_y, float px, uint32_t color, const std::string& value,
              XPLMJustification_t justification = xplm_JustLeft) const {
        if (font == nullptr || value.empty()) return;
        XPLMFontDrawString(font, color, px, ox + x, oy + baseline_y, value.c_str(), justification);
    }

    float vertical_baseline(float px, float center_y) const {
        if (font == nullptr) return center_y;
        XPLMFontMetrics_t metrics = {};
        metrics.structSize = sizeof(metrics);
        XPLMFontGetMetrics(font, px, &metrics);
        return center_y - (metrics.lineAscent - metrics.lineDescent) * 0.5f;
    }

    // Vertically centered while keeping the requested horizontal anchor.
    // Use text_center only when the x coordinate is also the box midpoint.
    void text_middle(float x, float center_y, float px, uint32_t color,
                     const std::string& value,
                     XPLMJustification_t justification = xplm_JustLeft) const {
        text(x, vertical_baseline(px, center_y), px, color, value, justification);
    }

    void text_center(float center_x, float center_y, float px, uint32_t color,
                     const std::string& value) const {
        text_middle(center_x, center_y, px, color, value, xplm_JustCenter);
    }
};

void draw_button(const Canvas& c, const Rect& r, const std::string& label, float font_px,
                 bool hovered, bool primary) {
    const uint32_t background = primary
                                    ? (hovered ? rgba(0.46f, 0.89f, 0.96f) : rgba(0.27f, 0.77f, 0.87f))
                                    : (hovered ? rgba(0.17f, 0.26f, 0.37f) : rgba(0.105f, 0.16f, 0.24f));
    const uint32_t border = primary ? rgba(0.58f, 0.94f, 0.99f, 0.9f) : rgba(0.28f, 0.40f, 0.53f);
    const uint32_t text_color = primary ? rgba(0.025f, 0.07f, 0.10f) : rgba(0.93f, 0.96f, 0.99f);
    c.rect(r.x, r.y, r.w, r.h, background);
    c.outline(r.x, r.y, r.w, r.h, 1.0f, border);
    c.text_center(r.x + r.w * 0.5f, r.y + r.h * 0.5f, font_px, text_color, label);
}

// --------------------------------------------------------------------------
// Settings window layout and drawing
// --------------------------------------------------------------------------

enum SliderIndex : int {
    kSliderSpan = 0,
    kSliderArc = 1,
    kSliderAutoStop = 2,
    kSliderPan = 3,
    kSliderZoom = 4,
    kSliderRainbow = 5,
    kSliderLeftSpeed = 6,
    kSliderLeftElevation = 7,
    kSliderLeftStream = 8,
    kSliderLeftMist = 9,
    kSliderRightSpeed = 10,
    kSliderRightElevation = 11,
    kSliderRightStream = 12,
    kSliderRightMist = 13,
    kSliderCount = 14,
};

struct SliderSpec {
    float minimum;
    float maximum;
    float step;
    UiText label;
};

constexpr SliderSpec kSliderSpecs[kSliderCount] = {
    {kMinGateSpanM, kMaxGateSpanM, 1.0f, UiText::LabelGateSpan},
    {kMinArcHeightM, kMaxArcHeightM, 1.0f, UiText::LabelArcHeight},
    {0.0f, kMaxAutoStopSeconds, 5.0f, UiText::LabelAutoStop},
    {kMinSpeedScale, kMaxSpeedScale, 0.05f, UiText::LabelPanSpeed},
    {kMinSpeedScale, kMaxSpeedScale, 0.05f, UiText::LabelZoomSpeed},
    {kMinRainbowStrength, kMaxRainbowStrength, 0.05f, UiText::LabelRainbowStrength},
    {kMinTruckSpeedScale, kMaxTruckSpeedScale, 0.05f, UiText::LabelTruckSpeed},
    {kMinTruckElevationOffsetDeg, kMaxTruckElevationOffsetDeg, 0.5f, UiText::LabelTruckElevation},
    {kMinTruckFlowScale, kMaxTruckFlowScale, 0.05f, UiText::LabelTruckStreamDensity},
    {kMinTruckFlowScale, kMaxTruckFlowScale, 0.05f, UiText::LabelTruckMistDensity},
    {kMinTruckSpeedScale, kMaxTruckSpeedScale, 0.05f, UiText::LabelTruckSpeed},
    {kMinTruckElevationOffsetDeg, kMaxTruckElevationOffsetDeg, 0.5f, UiText::LabelTruckElevation},
    {kMinTruckFlowScale, kMaxTruckFlowScale, 0.05f, UiText::LabelTruckStreamDensity},
    {kMinTruckFlowScale, kMaxTruckFlowScale, 0.05f, UiText::LabelTruckMistDensity},
};

struct SettingsLayout {
    float s = 1.0f;
    Rect title_drag;
    Rect close_button;
    float title_baseline = 0.0f;
    float top_divider_y = 0.0f;
    float footer_divider_y = 0.0f;
    float apply_baseline = 0.0f;
    float section_baseline[5] = {};
    Rect truck_model_buttons[kTruckModelCount];
    float slider_label_baseline[kSliderCount] = {};
    float slider_track_y[kSliderCount] = {};
    Rect slider_track[kSliderCount];
    Rect slider_hit[kSliderCount];
    float truck_heading_baseline = 0.0f;
    Rect truck_panel[2];
    float intensity_label_baseline = 0.0f;
    Rect intensity_buttons[3];
    Rect hint_hit;
    float hint_center_y = 0.0f;
    Rect language_buttons[3];
    Rect restore;
    Rect cancel;
    Rect save;
};

SettingsLayout make_settings_layout(float w, float h) {
    SettingsLayout l;
    l.s = w / kSettingsLogicalW;
    const float s = l.s;
    l.title_drag = {0.0f, h - 60.0f * s, w, 60.0f * s};
    l.close_button = {w - 50.0f * s, h - 48.0f * s, 34.0f * s, 34.0f * s};
    l.title_baseline = h - 37.0f * s;
    l.top_divider_y = h - 60.0f * s;
    l.footer_divider_y = h - (1068.0f + kSettingsLowerBlockShift) * s;
    l.apply_baseline = h - (1040.0f + kSettingsLowerBlockShift) * s;

    // Offsets from the top edge keep the upper controls in place. The truck
    // model selector sits between the water settings and the per-truck block;
    // everything below it moves down by the same amount.
    l.section_baseline[0] = h - 86.0f * s;
    l.section_baseline[1] = h - 440.0f * s;
    l.section_baseline[2] = h - (450.0f + kSettingsLowerBlockShift) * s;
    l.section_baseline[3] = h - (750.0f + kSettingsLowerBlockShift) * s;
    l.section_baseline[4] = h - (950.0f + kSettingsLowerBlockShift) * s;

    l.slider_label_baseline[0] = h - 118.0f * s;
    l.slider_label_baseline[1] = h - 182.0f * s;
    l.slider_label_baseline[2] = h - 318.0f * s;
    l.slider_label_baseline[3] = h - (782.0f + kSettingsLowerBlockShift) * s;
    l.slider_label_baseline[4] = h - (842.0f + kSettingsLowerBlockShift) * s;
    l.slider_label_baseline[kSliderRainbow] = h - 382.0f * s;

    l.slider_track_y[0] = h - 141.0f * s;
    l.slider_track_y[1] = h - 205.0f * s;
    l.slider_track_y[2] = h - 341.0f * s;
    l.slider_track_y[3] = h - (805.0f + kSettingsLowerBlockShift) * s;
    l.slider_track_y[4] = h - (865.0f + kSettingsLowerBlockShift) * s;
    l.slider_track_y[kSliderRainbow] = h - 405.0f * s;

    const float modelGap = 8.0f * s;
    const float modelWidth = (w - 80.0f * s - 3.0f * modelGap) / 4.0f;
    for (int i = 0; i < kTruckModelCount; ++i) {
        l.truck_model_buttons[i] = {40.0f * s + static_cast<float>(i) * (modelWidth + modelGap),
                                    h - 491.0f * s, modelWidth, 36.0f * s};
    }

    for (int i = 0; i < kSliderCount; ++i) {
        if (i >= kSliderLeftSpeed) continue;
        l.slider_track[i] = {40.0f * s, l.slider_track_y[i] - 2.0f * s, w - 80.0f * s, 4.0f * s};
        l.slider_hit[i] = {32.0f * s, l.slider_track_y[i] - 18.0f * s, w - 64.0f * s, 36.0f * s};
    }
    const float column_gap = 32.0f * s;
    const float column_width = (w - 80.0f * s - column_gap) * 0.5f;
    constexpr float kTruckLabelOffsets[4] = {
        510.0f + kSettingsLowerBlockShift, 562.0f + kSettingsLowerBlockShift,
        614.0f + kSettingsLowerBlockShift, 666.0f + kSettingsLowerBlockShift};
    constexpr float kTruckTrackOffsets[4] = {
        532.0f + kSettingsLowerBlockShift, 584.0f + kSettingsLowerBlockShift,
        636.0f + kSettingsLowerBlockShift, 688.0f + kSettingsLowerBlockShift};
    l.truck_heading_baseline = h - (479.0f + kSettingsLowerBlockShift) * s;
    for (int side = 0; side < 2; ++side) {
        const float column_x = 40.0f * s + static_cast<float>(side) * (column_width + column_gap);
        l.truck_panel[side] = {column_x - 12.0f * s,
                               h - (714.0f + kSettingsLowerBlockShift) * s,
                               column_width + 24.0f * s, 220.0f * s};
        for (int row = 0; row < 4; ++row) {
            const int index = kSliderLeftSpeed + side * 4 + row;
            l.slider_label_baseline[index] = h - kTruckLabelOffsets[row] * s;
            l.slider_track_y[index] = h - kTruckTrackOffsets[row] * s;
            l.slider_track[index] = {column_x, l.slider_track_y[index] - 2.0f * s, column_width,
                                     4.0f * s};
            l.slider_hit[index] = {column_x - 8.0f * s, l.slider_track_y[index] - 18.0f * s,
                                   column_width + 16.0f * s, 36.0f * s};
        }
    }

    l.intensity_label_baseline = h - 246.0f * s;
    const float innerWidth = w - 80.0f * s;
    const float gap = 8.0f * s;
    const float segmentWidth = (innerWidth - 2.0f * gap) / 3.0f;
    for (int i = 0; i < 3; ++i) {
        l.intensity_buttons[i] = {40.0f * s + static_cast<float>(i) * (segmentWidth + gap),
                                  h - 292.0f * s, segmentWidth, 34.0f * s};
        l.language_buttons[i] = {40.0f * s + static_cast<float>(i) * (segmentWidth + gap),
                                 h - (1002.0f + kSettingsLowerBlockShift) * s, segmentWidth,
                                 38.0f * s};
    }

    l.hint_center_y = h - (903.0f + kSettingsLowerBlockShift) * s;
    l.hint_hit = {32.0f * s, h - (931.0f + kSettingsLowerBlockShift) * s, w - 64.0f * s,
                  50.0f * s};

    l.restore = {28.0f * s, 24.0f * s, 156.0f * s, 42.0f * s};
    l.save = {w - 28.0f * s - 160.0f * s, 24.0f * s, 160.0f * s, 42.0f * s};
    l.cancel = {l.save.x - 12.0f * s - 112.0f * s, 24.0f * s, 112.0f * s, 42.0f * s};
    return l;
}

float slider_value(const Settings& s, int index) {
    if (index >= kSliderLeftSpeed && index < kSliderCount) {
        const int relative = index - kSliderLeftSpeed;
        const TruckWaterTuning& truck = s.trucks[relative / 4];
        switch (relative % 4) {
            case 0:
                return truck.speed_scale;
            case 1:
                return truck.elevation_offset_deg;
            case 2:
                return truck.stream_scale;
            case 3:
                return truck.mist_scale;
            default:
                return 0.0f;
        }
    }
    switch (index) {
        case kSliderSpan:
            return s.gate_span_m;
        case kSliderArc:
            return s.arc_height_m;
        case kSliderAutoStop:
            return s.auto_stop_seconds;
        case kSliderPan:
            return s.pan_speed;
        case kSliderZoom:
            return s.zoom_speed;
        case kSliderRainbow:
            return s.rainbow_strength;
        default:
            return 0.0f;
    }
}

void set_slider_value(Settings& s, int index, float value) {
    if (index >= kSliderLeftSpeed && index < kSliderCount) {
        const int relative = index - kSliderLeftSpeed;
        TruckWaterTuning& truck = s.trucks[relative / 4];
        switch (relative % 4) {
            case 0:
                truck.speed_scale = value;
                break;
            case 1:
                truck.elevation_offset_deg = value;
                break;
            case 2:
                truck.stream_scale = value;
                break;
            case 3:
                truck.mist_scale = value;
                break;
            default:
                break;
        }
        return;
    }
    switch (index) {
        case kSliderSpan:
            s.gate_span_m = value;
            break;
        case kSliderArc:
            s.arc_height_m = value;
            break;
        case kSliderAutoStop:
            s.auto_stop_seconds = value;
            break;
        case kSliderPan:
            s.pan_speed = value;
            break;
        case kSliderZoom:
            s.zoom_speed = value;
            break;
        case kSliderRainbow:
            s.rainbow_strength = value;
            break;
        default:
            break;
    }
}

std::string slider_value_text(const Settings& s, int index, UiLanguage lang) {
    const float value = slider_value(s, index);
    if (index == kSliderAutoStop && value <= 0.0f) {
        return text(UiText::ValueContinuous, lang);
    }
    if (index == kSliderSpan || index == kSliderArc) {
        return format_text(text(UiText::ValueMetersFmt, lang), value);
    }
    if (index == kSliderAutoStop) {
        return format_text(text(UiText::ValueSecondsFmt, lang), value);
    }
    if (index == kSliderRainbow) {
        if (value <= 0.001f) return text(UiText::ValueOff, lang);
        return format_text(text(UiText::ValuePercentFmt, lang), value * 100.0f);
    }
    if (index == kSliderLeftElevation || index == kSliderRightElevation) {
        if (std::fabs(value) < 0.05f) {
            return format_text(text(UiText::ValueDegreesFmt, lang), 0.0f);
        }
        return format_text(text(UiText::ValueSignedDegreesFmt, lang), value);
    }
    return format_text(text(UiText::ValueSpeedFmt, lang), value);
}

void apply_slider_from_x(Settings& settings, int index, float x, const SettingsLayout& layout) {
    const SliderSpec& spec = kSliderSpecs[index];
    const Rect& track = layout.slider_track[index];
    const float t = std::clamp((x - track.x) / std::max(1.0f, track.w), 0.0f, 1.0f);
    const float raw = spec.minimum + (spec.maximum - spec.minimum) * t;
    float stepped = spec.minimum + std::round((raw - spec.minimum) / spec.step) * spec.step;
    stepped = std::clamp(stepped, spec.minimum, spec.maximum);
    set_slider_value(settings, index, stepped);
    clamp_settings(settings);
}

bool mouse_local_to_window(XPLMWindowID window, float& out_x, float& out_y, float& out_w,
                           float& out_h) {
    int mouse_x = 0;
    int mouse_y = 0;
    XPLMGetMouseLocationGlobal(&mouse_x, &mouse_y);
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(window, &left, &top, &right, &bottom);
    out_w = static_cast<float>(right - left);
    out_h = static_cast<float>(top - bottom);
    out_x = static_cast<float>(mouse_x - left);
    out_y = static_cast<float>(mouse_y - bottom);
    return mouse_x >= left && mouse_x <= right && mouse_y >= bottom && mouse_y <= top;
}

void settings_window_draw(XPLMWindowID window_id, void*) {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(window_id, &left, &top, &right, &bottom);
    Canvas c{g_font, static_cast<float>(left), static_cast<float>(bottom),
             static_cast<float>(right - left), static_cast<float>(top - bottom)};
    const float w = c.w;
    const float h = c.h;
    const SettingsLayout l = make_settings_layout(w, h);
    const float s = l.s;
    const UiLanguage lang = resolve_language(g_edit_settings.language, g_host_language);

    float mx = 0.0f;
    float my = 0.0f;
    float mw = 0.0f;
    float mh = 0.0f;
    const bool mouse_in = mouse_local_to_window(window_id, mx, my, mw, mh);

    XPLMSetLineCap(xplm_LineCapRound);

    const uint32_t background = rgba(0.050f, 0.076f, 0.112f);
    const uint32_t text_primary = rgba(0.945f, 0.970f, 0.995f);
    const uint32_t text_secondary = rgba(0.62f, 0.71f, 0.80f);
    const uint32_t text_section = rgba(0.43f, 0.78f, 0.88f);
    const uint32_t accent = rgba(0.27f, 0.77f, 0.87f);
    const uint32_t accent_bright = rgba(0.47f, 0.90f, 0.97f);
    const uint32_t divider = rgba(0.20f, 0.30f, 0.40f);
    const uint32_t button_bg = rgba(0.105f, 0.16f, 0.24f);
    const uint32_t button_hover = rgba(0.18f, 0.27f, 0.38f);
    const uint32_t selected_bg = rgba(0.11f, 0.32f, 0.39f);
    const uint32_t track_bg = rgba(0.17f, 0.23f, 0.31f);

    c.rect(0.0f, 0.0f, w, h, background);
    c.rect(0.0f, h - 4.0f * s, w, 4.0f * s, accent);
    c.text(28.0f * s, l.title_baseline, 24.0f * s, text_primary,
           text(UiText::SettingsTitle, lang));
    c.text(w - 68.0f * s, h - 36.0f * s, 11.5f * s, text_secondary, kPluginVersion,
           xplm_JustRight);
    c.rect(0.0f, l.top_divider_y, w, 1.0f, divider);

    const bool close_hover = mouse_in && l.close_button.contains(mx, my);
    if (close_hover) {
        c.rect(l.close_button.x, l.close_button.y, l.close_button.w, l.close_button.h,
               rgba(0.22f, 0.30f, 0.40f));
    }
    const float cx = l.close_button.x + l.close_button.w * 0.5f;
    const float cy = l.close_button.y + l.close_button.h * 0.5f;
    const float xr = 6.0f * s;
    c.line(cx - xr, cy - xr, cx + xr, cy + xr, 2.0f * s, close_hover ? accent_bright : text_secondary);
    c.line(cx - xr, cy + xr, cx + xr, cy - xr, 2.0f * s, close_hover ? accent_bright : text_secondary);

    static const UiText kSectionLabels[5] = {
        UiText::SectionWaterGate, UiText::SectionTruckModel, UiText::SectionTruckTuning,
        UiText::SectionCamera, UiText::SectionLanguage};
    for (int i = 0; i < 5; ++i) {
        c.text(40.0f * s, l.section_baseline[i], 13.0f * s, text_section,
               text(kSectionLabels[i], lang));
    }
    c.text(w - 40.0f * s, l.section_baseline[1], 12.0f * s, text_secondary,
           text(UiText::TruckModelHint, lang), xplm_JustRight);
    c.text(w - 40.0f * s, l.section_baseline[2], 12.0f * s, text_secondary,
           text(UiText::TruckTuningHint, lang), xplm_JustRight);

    static const UiText kTruckModelLabels[kTruckModelCount] = {
        UiText::TruckModelSmall, UiText::TruckModelStriker4x4, UiText::TruckModelStriker6x6,
        UiText::TruckModelStriker8x8};
    const int selected_model = truck_model_index(g_edit_settings.truck_model);
    for (int i = 0; i < kTruckModelCount; ++i) {
        const Rect& r = l.truck_model_buttons[i];
        const bool selected = selected_model == i;
        const bool hovered = mouse_in && r.contains(mx, my);
        c.rect(r.x, r.y, r.w, r.h, selected ? selected_bg : (hovered ? button_hover : button_bg));
        if (selected) c.outline(r.x, r.y, r.w, r.h, 1.5f * s, accent_bright);
        float font_px = 15.0f * s;
        const std::string label = text(kTruckModelLabels[i], lang);
        const float measured = c.measure(font_px, label);
        if (measured > r.w - 16.0f * s) {
            font_px = fit_font_px(font_px, measured, r.w - 16.0f * s);
        }
        c.text_center(r.x + r.w * 0.5f, r.y + r.h * 0.5f, font_px,
                      selected ? accent_bright : text_primary, label);
    }

    static const UiText kTruckTitles[2] = {UiText::TruckLeftTitle, UiText::TruckRightTitle};
    for (int side = 0; side < 2; ++side) {
        const Rect& panel = l.truck_panel[side];
        c.rect(panel.x, panel.y, panel.w, panel.h, rgba(0.072f, 0.105f, 0.148f, 0.78f));
        c.outline(panel.x, panel.y, panel.w, panel.h, 1.0f, rgba(0.20f, 0.31f, 0.42f, 0.62f));
        const float column_x = l.slider_track[kSliderLeftSpeed + side * 4].x;
        // Match the built-in models and the aircraft-nose convention: #1 is
        // the green left truck; #2 is the red right truck.
        const uint32_t marker_color =
            truck_marker_color(side) == TruckMarkerColor::Green
                ? rgba(0.46f, 0.88f, 0.64f)
                : rgba(0.98f, 0.48f, 0.36f);
        c.circle(column_x + 4.0f * s, l.truck_heading_baseline + 5.0f * s, 3.0f * s,
                 marker_color);
        c.text(column_x + 14.0f * s, l.truck_heading_baseline, 14.0f * s, accent_bright,
               text(kTruckTitles[side], lang));
    }

    for (int i = 0; i < kSliderCount; ++i) {
        const SliderSpec& spec = kSliderSpecs[i];
        const float label_x = l.slider_track[i].x;
        const float value_x = l.slider_track[i].x + l.slider_track[i].w;
        c.text(label_x, l.slider_label_baseline[i], 15.0f * s, text_primary,
               text(spec.label, lang));
        c.text(value_x, l.slider_label_baseline[i], 15.0f * s, text_primary,
               slider_value_text(g_edit_settings, i, lang), xplm_JustRight);

        const float value = slider_value(g_edit_settings, i);
        const float t = std::clamp((value - spec.minimum) / (spec.maximum - spec.minimum), 0.0f, 1.0f);
        const float track_y = l.slider_track_y[i];
        c.rect(l.slider_track[i].x, track_y - 2.0f * s, l.slider_track[i].w, 4.0f * s, track_bg);
        c.rect(l.slider_track[i].x, track_y - 2.0f * s, l.slider_track[i].w * t, 4.0f * s, accent);
        const bool slider_hover = mouse_in && l.slider_hit[i].contains(mx, my);
        const bool active = g_settings_drag_slider == i;
        const float knob_radius = (slider_hover || active ? 9.0f : 7.0f) * s;
        const float knob_x = l.slider_track[i].x + l.slider_track[i].w * t;
        c.circle(knob_x, track_y, knob_radius, accent_bright);
        c.circle(knob_x, track_y, std::max(1.5f, knob_radius - 3.0f * s), background);
        c.circle(knob_x, track_y, std::max(1.0f, knob_radius - 5.0f * s), accent_bright);
    }

    c.text(40.0f * s, l.intensity_label_baseline, 15.0f * s, text_primary,
           text(UiText::LabelSprayIntensity, lang));
    static const UiText kIntensityLabels[3] = {UiText::IntensityLight, UiText::IntensityStandard,
                                                UiText::IntensityHeavy};
    for (int i = 0; i < 3; ++i) {
        const Rect& r = l.intensity_buttons[i];
        const bool selected = g_edit_settings.spray_intensity == i;
        const bool hovered = mouse_in && r.contains(mx, my);
        c.rect(r.x, r.y, r.w, r.h, selected ? selected_bg : (hovered ? button_hover : button_bg));
        if (selected) c.outline(r.x, r.y, r.w, r.h, 1.5f * s, accent_bright);
        c.text_center(r.x + r.w * 0.5f, r.y + r.h * 0.5f, 15.0f * s,
                      selected ? accent_bright : text_primary, text(kIntensityLabels[i], lang));
    }

    const bool hints_hover = mouse_in && l.hint_hit.contains(mx, my);
    if (hints_hover) {
        c.rect(l.hint_hit.x, l.hint_hit.y, l.hint_hit.w, l.hint_hit.h,
               rgba(0.15f, 0.22f, 0.31f, 0.45f));
    }
    const Rect box{40.0f * s, l.hint_center_y - 12.0f * s, 24.0f * s, 24.0f * s};
    c.rect(box.x, box.y, box.w, box.h, g_edit_settings.show_hints ? accent : button_bg);
    c.outline(box.x, box.y, box.w, box.h, 1.0f * s,
              g_edit_settings.show_hints ? accent_bright : rgba(0.33f, 0.44f, 0.55f));
    if (g_edit_settings.show_hints) {
        c.line(box.x + 5.0f * s, box.y + 12.0f * s, box.x + 10.0f * s, box.y + 7.0f * s,
               2.0f * s, rgba(0.02f, 0.07f, 0.10f));
        c.line(box.x + 10.0f * s, box.y + 7.0f * s, box.x + 19.0f * s, box.y + 17.0f * s,
               2.0f * s, rgba(0.02f, 0.07f, 0.10f));
    }
    // 77 is the label's left edge just after the checkbox, not its center.
    c.text_middle(box.x + box.w + 13.0f * s, l.hint_center_y, 15.0f * s, text_primary,
                  text(UiText::LabelShowHints, lang));

    static const UiText kLanguageLabels[3] = {UiText::LanguageAuto, UiText::LanguageChinese,
                                               UiText::LanguageEnglish};
    const int selected_language = static_cast<int>(g_edit_settings.language);
    for (int i = 0; i < 3; ++i) {
        const Rect& r = l.language_buttons[i];
        const bool selected = selected_language == i;
        const bool hovered = mouse_in && r.contains(mx, my);
        c.rect(r.x, r.y, r.w, r.h, selected ? selected_bg : (hovered ? button_hover : button_bg));
        if (selected) c.outline(r.x, r.y, r.w, r.h, 1.5f * s, accent_bright);
        float font_px = 15.0f * s;
        const std::string label = text(kLanguageLabels[i], lang);
        const float measured = c.measure(font_px, label);
        if (measured > r.w - 16.0f * s) {
            font_px = std::max(10.0f * s, font_px * (r.w - 16.0f * s) / std::max(1.0f, measured));
        }
        c.text_center(r.x + r.w * 0.5f, r.y + r.h * 0.5f, font_px,
                      selected ? accent_bright : text_primary, label);
    }

    c.text(40.0f * s, l.apply_baseline, 13.0f * s, text_secondary,
           text(UiText::SettingsApplyHint, lang));
    c.rect(0.0f, l.footer_divider_y, w, 1.0f, divider);

    const float footer_font = 15.0f * s;
    draw_button(c, l.restore, text(UiText::ButtonRestoreDefaults, lang), footer_font,
                mouse_in && l.restore.contains(mx, my), false);
    draw_button(c, l.cancel, text(UiText::ButtonCancel, lang), footer_font,
                mouse_in && l.cancel.contains(mx, my), false);
    draw_button(c, l.save, text(UiText::ButtonSaveClose, lang), footer_font,
                mouse_in && l.save.contains(mx, my), true);
}

void set_settings_close_requested() {
    g_settings_close_requested = true;
    wake_flight_loop();
}

bool commit_edit_settings() {
    clamp_settings(g_edit_settings);
    const TruckModel previous_model = g_settings.truck_model;
    const TruckModel next_model = g_edit_settings.truck_model;
    const bool replace_live_trucks = g_gate.active && previous_model != next_model;
    TruckPair replacement;
    if (replace_live_trucks) {
        if (!ensure_truck_assets(next_model)) {
            show_notice(UiText::ErrMissingTruck, true);
            WG_ERROR("Could not switch active gate to fire truck model %s: assets unavailable.",
                     truck_model_info(next_model).key);
            return false;
        }
        if (!create_truck_pair(next_model, replacement)) {
            show_notice(UiText::ErrAssetLoad, true);
            WG_ERROR("Could not create instances for fire truck model %s; keeping %s.",
                     truck_model_info(next_model).key, truck_model_info(previous_model).key);
            return false;
        }
    }
    if (!save_settings_file(g_edit_settings)) {
        if (replacement.left != nullptr || replacement.right != nullptr) {
            destroy_truck_pair(replacement);
        }
        show_notice(UiText::ErrSettingsSave, true);
        return false;
    }
    g_settings = g_edit_settings;
    if (replace_live_trucks) {
        destroy_truck_pair(g_gate.trucks);
        g_gate.trucks = replacement;
        g_gate.turret_motion_initialized = false;
        WG_INFO("Active gate switched to fire truck model %s (left/green=%s, right/red=%s).",
                truck_model_info(next_model).key, truck_model_info(next_model).left_asset,
                truck_model_info(next_model).right_asset);
    }
    WG_INFO("Settings saved: span=%.1f arc=%.1f intensity=%d autostop=%.1f pan=%.2f zoom=%.2f "
            "rainbow=%.0f%% hints=%d language=%d truck_model=%s",
            g_settings.gate_span_m, g_settings.arc_height_m, g_settings.spray_intensity,
            g_settings.auto_stop_seconds, g_settings.pan_speed, g_settings.zoom_speed,
            g_settings.rainbow_strength * 100.0f, g_settings.show_hints ? 1 : 0,
            static_cast<int>(g_settings.language), truck_model_info(g_settings.truck_model).key);
    WG_INFO("Truck water saved: L speed=%.2fx elev=%+.1f deg core=%.2fx mist=%.2fx | "
            "R speed=%.2fx elev=%+.1f deg core=%.2fx mist=%.2fx",
            g_settings.trucks[0].speed_scale, g_settings.trucks[0].elevation_offset_deg,
            g_settings.trucks[0].stream_scale, g_settings.trucks[0].mist_scale,
            g_settings.trucks[1].speed_scale, g_settings.trucks[1].elevation_offset_deg,
            g_settings.trucks[1].stream_scale, g_settings.trucks[1].mist_scale);

    if (g_gate.active) {
        g_gate.span = g_settings.gate_span_m;
        g_gate.arc_height = g_settings.arc_height_m;
        WG_INFO("Gate remains at %.7f, %.7f, %.2f m MSL; applied span=%.1f arc=%.1f.",
                g_gate.center_lat, g_gate.center_lon, g_gate.center_alt, g_gate.span,
                g_gate.arc_height);
        apply_gate_settings_now();
    }
    update_menu_state();
    wake_flight_loop();
    show_notice(UiText::ToastSettingsSaved, false);
    return true;
}

int settings_window_mouse(XPLMWindowID window_id, int x, int y, XPLMMouseStatus status, void*) {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(window_id, &left, &top, &right, &bottom);
    const float w = static_cast<float>(right - left);
    const float h = static_cast<float>(top - bottom);
    const float lx = static_cast<float>(x - left);
    const float ly = static_cast<float>(y - bottom);
    const SettingsLayout l = make_settings_layout(w, h);

    if (status == xplm_MouseDown) {
        if (l.close_button.contains(lx, ly)) {
            set_settings_close_requested();
            return 1;
        }
        if (l.title_drag.contains(lx, ly)) {
            g_settings_title_dragging = true;
            g_settings_title_offset_x = x - left;
            g_settings_title_offset_y = y - bottom;
            return 1;
        }
        for (int i = 0; i < kSliderCount; ++i) {
            if (l.slider_hit[i].contains(lx, ly)) {
                g_settings_drag_slider = i;
                apply_slider_from_x(g_edit_settings, i, lx, l);
                return 1;
            }
        }
        for (int i = 0; i < kTruckModelCount; ++i) {
            if (l.truck_model_buttons[i].contains(lx, ly)) {
                g_edit_settings.truck_model = static_cast<TruckModel>(i);
                return 1;
            }
        }
        for (int i = 0; i < 3; ++i) {
            if (l.intensity_buttons[i].contains(lx, ly)) {
                g_edit_settings.spray_intensity = i;
                clamp_settings(g_edit_settings);
                return 1;
            }
        }
        if (l.hint_hit.contains(lx, ly)) {
            g_edit_settings.show_hints = !g_edit_settings.show_hints;
            return 1;
        }
        for (int i = 0; i < 3; ++i) {
            if (l.language_buttons[i].contains(lx, ly)) {
                g_edit_settings.language = static_cast<LanguageSetting>(i);
                return 1;
            }
        }
        if (l.restore.contains(lx, ly)) {
            g_edit_settings = default_settings();
            clamp_settings(g_edit_settings);
            return 1;
        }
        if (l.cancel.contains(lx, ly)) {
            set_settings_close_requested();
            return 1;
        }
        if (l.save.contains(lx, ly)) {
            if (commit_edit_settings()) {
                set_settings_close_requested();
            }
            return 1;
        }
        return 1;
    }

    if (status == xplm_MouseDrag) {
        if (g_settings_title_dragging) {
            const int new_left = x - g_settings_title_offset_x;
            const int new_bottom = y - g_settings_title_offset_y;
            int screen_left = 0;
            int screen_top = 0;
            int screen_right = 0;
            int screen_bottom = 0;
            XPLMGetScreenBoundsGlobal(&screen_left, &screen_top, &screen_right, &screen_bottom);
            const int width = right - left;
            const int height = top - bottom;
            const int clamped_left =
                std::clamp(new_left, screen_left - width + 80, screen_right - 80);
            const int clamped_bottom =
                std::clamp(new_bottom, screen_bottom - height + 60, screen_top - 60);
            XPLMSetWindowGeometry(window_id, clamped_left, clamped_bottom + height,
                                  clamped_left + width, clamped_bottom);
            return 1;
        }
        if (g_settings_drag_slider >= 0) {
            apply_slider_from_x(g_edit_settings, g_settings_drag_slider, lx, l);
            return 1;
        }
        return 1;
    }

    if (status == xplm_MouseUp) {
        if (g_settings_drag_slider >= 0) {
            apply_slider_from_x(g_edit_settings, g_settings_drag_slider, lx, l);
            g_settings_drag_slider = -1;
        }
        g_settings_title_dragging = false;
        return 1;
    }
    return 1;
}

void settings_window_key(XPLMWindowID, char, XPLMKeyFlags flags, char virtual_key, void*,
                         int losing_focus) {
    if (losing_focus) return;
    if ((flags & xplm_DownFlag) == 0) return;
    const unsigned char vk = static_cast<unsigned char>(virtual_key);
    if (vk == XPLM_VK_ESCAPE) {
        set_settings_close_requested();
    }
}

void close_settings_window() {
    g_settings_close_requested = false;
    g_settings_title_dragging = false;
    g_settings_drag_slider = -1;
    if (g_settings_window != nullptr) {
        if (XPLMHasKeyboardFocus(g_settings_window)) {
            XPLMTakeKeyboardFocus(nullptr);
        }
        XPLMDestroyWindow(g_settings_window);
        g_settings_window = nullptr;
    }
    g_settings_open = false;
}

void open_settings_window() {
    if (g_planner.active) {
        finish_planning(2);
    }
    if (g_settings_window != nullptr) {
        XPLMBringWindowToFront(g_settings_window);
        XPLMTakeKeyboardFocus(g_settings_window);
        return;
    }
    destroy_notice();
    g_edit_settings = settings_for_editor(g_settings, g_gate.active, g_gate.span,
                                          g_gate.arc_height);

    int screen_left = 0;
    int screen_top = 0;
    int screen_right = 0;
    int screen_bottom = 0;
    XPLMGetScreenBoundsGlobal(&screen_left, &screen_top, &screen_right, &screen_bottom);
    const float sw = static_cast<float>(screen_right - screen_left);
    const float sh = static_cast<float>(screen_top - screen_bottom);
    float scale = std::min((sw - 60.0f) / kSettingsLogicalW, (sh - 100.0f) / kSettingsLogicalH);
    scale = std::clamp(scale, 0.55f, 1.0f);
    const float w = kSettingsLogicalW * scale;
    const float h = kSettingsLogicalH * scale;
    const int left = screen_left + static_cast<int>((sw - w) * 0.5f);
    const int bottom = screen_bottom + static_cast<int>((sh - h) * 0.5f);

    XPLMCreateWindow_t params = {};
    params.structSize = sizeof(params);
    params.left = left;
    params.top = bottom + static_cast<int>(h);
    params.right = left + static_cast<int>(w);
    params.bottom = bottom;
    params.visible = 1;
    params.drawWindowFunc = settings_window_draw;
    params.handleMouseClickFunc = settings_window_mouse;
    params.handleKeyFunc = settings_window_key;
    params.decorateAsFloatingWindow = xplm_WindowDecorationSelfDecorated;
    params.layer = xplm_WindowLayerFloatingWindows;
    params.contentType = xplm_WindowContentTypePanelGraphics;

    g_settings_window = XPLMCreateWindowEx(&params);
    if (g_settings_window == nullptr) {
        WG_ERROR("Could not create the settings window.");
        show_notice(UiText::ErrAssetLoad, true);
        return;
    }
    g_settings_open = true;
    g_settings_close_requested = false;
    XPLMTakeKeyboardFocus(g_settings_window);
    WG_INFO("Settings window opened (%.0fx%.0f boxels).", w, h);
}

// --------------------------------------------------------------------------
// Top-down geometry helpers
// --------------------------------------------------------------------------

struct HostFov {
    double horizontal = 70.0;
    double vertical = 40.0;
};

HostFov read_host_fov(double aspect) {
    HostFov fov;
    if (g_dr_hfov != nullptr) {
        const double h = static_cast<double>(XPLMGetDataf(g_dr_hfov));
        if (h > 5.0 && h < 175.0) fov.horizontal = h;
    }
    const double aspect_clamped = std::max(0.25, aspect);
    const double computed_vertical =
        2.0 * std::atan(std::tan(fov.horizontal * 0.5 * kDegToRad) / aspect_clamped) / kDegToRad;
    fov.vertical = computed_vertical;
    if (g_dr_vfov != nullptr) {
        const double v = static_cast<double>(XPLMGetDataf(g_dr_vfov));
        if (v > 5.0 && v < 175.0) fov.vertical = v;
    }
    return fov;
}

TopDownView make_topdown_view(float width, float height) {
    TopDownView view;
    view.target_x = g_planner.target_x;
    view.target_z = g_planner.target_z;
    view.ground_y = g_planner.target_ground_y;
    view.height_m = g_planner.camera_height;
    view.yaw_deg = g_planner.camera_yaw;
    const HostFov fov = read_host_fov(std::max(0.25, static_cast<double>(width) /
                                                     std::max(1.0, static_cast<double>(height))));
    view.horizontal_fov_deg = fov.horizontal;
    view.vertical_fov_deg = fov.vertical;
    return view;
}

double initial_camera_height(double span, float width, float height) {
    const HostFov fov = read_host_fov(std::max(0.25, static_cast<double>(width) /
                                                     std::max(1.0, static_cast<double>(height))));
    const double desired_world_width = span + 36.0;
    const double h = desired_world_width / (2.0 * std::tan(fov.horizontal * 0.5 * kDegToRad));
    return std::clamp(h, 35.0, 160.0);
}

bool update_placement_from_screen(float local_x, float local_y, float width, float height) {
    const TopDownView view = make_topdown_view(width, height);
    Vec2 world;
    if (!topdown_screen_to_ground(view, local_x, local_y, width, height, world)) return false;
    double ground = g_planner.target_ground_y;
    probe_ground(world.x, world.z, ground);
    g_planner.place_x = world.x;
    g_planner.place_z = world.z;
    g_planner.place_ground_y = ground;
    g_planner.place_valid = true;
    return true;
}

// --------------------------------------------------------------------------
// Planner overlay
// --------------------------------------------------------------------------

enum PlannerPending : int {
    kPendingNone = 0,
    kPendingConfirm = 1,
    kPendingCancel = 2,
};

enum PlannerButtonIndex : int {
    kPBZoomOut = 0,
    kPBZoomIn = 1,
    kPBWidthMinus = 2,
    kPBWidthPlus = 3,
    kPBRotateMinus = 4,
    kPBRotatePlus = 5,
    kPBCancel = 6,
    kPBConfirm = 7,
    kPBButtonCount = kPBConfirm + 1,
};

static_assert(kPBButtonCount == kPlannerButtonCount,
              "Planner button text and toolbar layout tables must have equal lengths");

constexpr UiText kPlannerButtonText[kPBButtonCount] = {
    UiText::ButtonZoomOut,    UiText::ButtonZoomIn,    UiText::ButtonWidthMinus,
    UiText::ButtonWidthPlus,  UiText::ButtonRotateMinus, UiText::ButtonRotatePlus,
    UiText::ButtonCancel,     UiText::ButtonConfirm,
};

struct PlannerLayout {
    float bar_scale = 1.0f;
    Rect bar;
    Rect buttons[kPBButtonCount];
    float info_scale = 1.0f;
    Rect info;
    float title_baseline = 0.0f;
    float stats_baseline = 0.0f;
    float hint_baseline[3] = {};
};

PlannerLayout make_planner_layout(float w, float h, bool show_hints) {
    PlannerLayout l;
    l.bar_scale = std::clamp((w - 24.0f) / kPlannerBarLogicalWidth, 0.62f, 1.0f);
    const float s = l.bar_scale;
    const float gap = kPlannerButtonGapLogical * s;
    const float bar_width = kPlannerBarLogicalWidth * s;
    const float bar_height = 60.0f * s;
    const float bar_x = (w - bar_width) * 0.5f;
    const float bar_y = 24.0f * s;
    l.bar = {bar_x, bar_y, bar_width, bar_height};
    const float button_height = 40.0f * s;
    float x = bar_x + kPlannerBarPaddingLogical * s;
    const float y = bar_y + (bar_height - button_height) * 0.5f;
    for (int i = 0; i < kPBButtonCount; ++i) {
        l.buttons[i] = {x, y, kPlannerButtonLogicalWidths[i] * s, button_height};
        x += kPlannerButtonLogicalWidths[i] * s + gap;
    }

    l.info_scale = std::clamp(std::min(w / 1440.0f, h / 900.0f), 0.68f, 1.0f);
    const float is = l.info_scale;
    const float info_height = (show_hints ? 140.0f : 68.0f) * is;
    l.info = {22.0f * is, h - 22.0f * is - info_height, 540.0f * is, info_height};
    l.title_baseline = l.info.y + l.info.h - 30.0f * is;
    l.stats_baseline = l.info.y + l.info.h - 54.0f * is;
    l.hint_baseline[0] = l.info.y + l.info.h - 80.0f * is;
    l.hint_baseline[1] = l.info.y + l.info.h - 101.0f * is;
    l.hint_baseline[2] = l.info.y + l.info.h - 122.0f * is;
    return l;
}

int hit_planner_button(float x, float y, const PlannerLayout& layout) {
    for (int i = 0; i < kPBButtonCount; ++i) {
        if (layout.buttons[i].contains(x, y)) return i;
    }
    return -1;
}

void refresh_planner_target_ground() {
    double y = g_planner.target_ground_y;
    if (probe_ground(g_planner.target_x, g_planner.target_z, y)) {
        g_planner.target_ground_y = y;
    }
}

void change_planner_zoom(bool zoom_in) {
    const double factor = 1.0 + 0.16 * std::clamp(g_settings.zoom_speed, kMinSpeedScale, kMaxSpeedScale);
    if (zoom_in) {
        g_planner.camera_height /= factor;
    } else {
        g_planner.camera_height *= factor;
    }
    g_planner.camera_height = std::clamp(g_planner.camera_height, kMinCameraHeightM, kMaxCameraHeightM);
}

void change_planner_span(double delta) {
    g_planner.span = std::clamp(g_planner.span + delta, static_cast<double>(kMinGateSpanM),
                                static_cast<double>(kMaxGateSpanM));
}

void change_planner_rotation(double delta) {
    g_planner.gate_yaw = normalize_heading(g_planner.gate_yaw + delta);
}

void activate_planner_button(int index) {
    switch (index) {
        case kPBZoomOut:
            change_planner_zoom(false);
            break;
        case kPBZoomIn:
            change_planner_zoom(true);
            break;
        case kPBWidthMinus:
            change_planner_span(-1.0);
            break;
        case kPBWidthPlus:
            change_planner_span(1.0);
            break;
        case kPBRotateMinus:
            change_planner_rotation(-5.0);
            break;
        case kPBRotatePlus:
            change_planner_rotation(5.0);
            break;
        case kPBCancel:
            if (g_planner.pending == kPendingNone) g_planner.pending = kPendingCancel;
            break;
        case kPBConfirm:
            if (g_planner.pending == kPendingNone) g_planner.pending = kPendingConfirm;
            break;
        default:
            break;
    }
}

void planner_window_draw(XPLMWindowID window_id, void*) {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(window_id, &left, &top, &right, &bottom);
    Canvas c{g_font, static_cast<float>(left), static_cast<float>(bottom),
             static_cast<float>(right - left), static_cast<float>(top - bottom)};
    const float w = c.w;
    const float h = c.h;
    const UiLanguage lang = resolve_language(g_settings.language, g_host_language);
    const PlannerLayout l = make_planner_layout(w, h, g_settings.show_hints);

    float mx = 0.0f;
    float my = 0.0f;
    float mw = 0.0f;
    float mh = 0.0f;
    const bool mouse_in = mouse_local_to_window(window_id, mx, my, mw, mh);

    XPLMSetLineCap(xplm_LineCapRound);
    c.rect(0.0f, 0.0f, w, h, rgba(0.012f, 0.025f, 0.042f, 0.18f));

    const TopDownView view = make_topdown_view(w, h);
    if (g_planner.place_valid) {
        const Vec2 centre{g_planner.place_x, g_planner.place_z};
        const GateLayout gate_layout =
            compute_gate_layout(centre, g_planner.gate_yaw, g_planner.span);
        double x1 = 0.0;
        double y1 = 0.0;
        double x2 = 0.0;
        double y2 = 0.0;
        if (topdown_world_to_screen(view, gate_layout.left, w, h, x1, y1) &&
            topdown_world_to_screen(view, gate_layout.right, w, h, x2, y2)) {
            const uint32_t guide = rgba(0.45f, 0.88f, 0.96f, 0.52f);
            c.line(static_cast<float>(x1), static_cast<float>(y1), static_cast<float>(x2),
                   static_cast<float>(y2), 1.6f, guide);
        }
        double cx = 0.0;
        double cy = 0.0;
        if (topdown_world_to_screen(view, centre, w, h, cx, cy)) {
            c.ring(static_cast<float>(cx), static_cast<float>(cy), 13.0f, 2.0f,
                   rgba(0.56f, 0.93f, 0.99f, 0.95f));
            c.circle(static_cast<float>(cx), static_cast<float>(cy), 2.3f,
                     rgba(0.72f, 0.97f, 1.0f));
        }
    }

    const float is = l.info_scale;
    c.rect(l.info.x, l.info.y, l.info.w, l.info.h, rgba(0.028f, 0.055f, 0.085f, 0.90f));
    c.outline(l.info.x, l.info.y, l.info.w, l.info.h, 1.0f, rgba(0.22f, 0.39f, 0.50f, 0.85f));
    c.rect(l.info.x, l.info.y, 4.0f * is, l.info.h, rgba(0.27f, 0.77f, 0.87f));
    // Every planner line is measured against the card's inner width. Static
    // font sizes and a fixed-width card used to leave translations and
    // high-DPI font metrics free to draw past the right border.
    const float info_text_x = l.info.x + 20.0f * is;
    const float info_text_width = std::max(1.0f, l.info.w - 40.0f * is);
    const auto draw_info_line = [&](float baseline, float preferred_px, uint32_t color,
                                    const std::string& value) {
        const float fitted_px =
            fit_font_px(preferred_px, c.measure(preferred_px, value), info_text_width);
        c.text(info_text_x, baseline, fitted_px, color, value);
    };
    draw_info_line(l.title_baseline, 22.0f * is, rgba(0.95f, 0.975f, 1.0f),
                   text(UiText::PlannerTitle, lang));
    const std::string stats = format_text(
        text(UiText::PlannerStatsFmt, lang), g_planner.span, g_planner.arc_height,
        normalize_heading(g_planner.gate_yaw));
    draw_info_line(l.stats_baseline, 14.0f * is, rgba(0.69f, 0.84f, 0.92f), stats);
    if (g_settings.show_hints) {
        draw_info_line(l.hint_baseline[0], 13.0f * is, rgba(0.78f, 0.85f, 0.92f),
                       text(UiText::PlannerHintPointer, lang));
        draw_info_line(l.hint_baseline[1], 13.0f * is, rgba(0.70f, 0.78f, 0.87f),
                       text(UiText::PlannerHintConfirm, lang));
        draw_info_line(l.hint_baseline[2], 13.0f * is, rgba(0.70f, 0.78f, 0.87f),
                       text(UiText::PlannerHintAdjust, lang));
    }

    const float bs = l.bar_scale;
    c.rect(l.bar.x, l.bar.y, l.bar.w, l.bar.h, rgba(0.028f, 0.055f, 0.085f, 0.92f));
    c.outline(l.bar.x, l.bar.y, l.bar.w, l.bar.h, 1.0f, rgba(0.22f, 0.39f, 0.50f, 0.85f));
    for (int i = 0; i < kPBButtonCount; ++i) {
        const bool hovered = mouse_in && l.buttons[i].contains(mx, my);
        draw_button(c, l.buttons[i], text(kPlannerButtonText[i], lang), 15.0f * bs, hovered,
                    i == kPBConfirm);
    }
}

int planner_window_mouse(XPLMWindowID window_id, int x, int y, XPLMMouseStatus status, void*) {
    if (!g_planner.active) return 1;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(window_id, &left, &top, &right, &bottom);
    const float w = static_cast<float>(right - left);
    const float h = static_cast<float>(top - bottom);
    const float lx = static_cast<float>(x - left);
    const float ly = static_cast<float>(y - bottom);
    const PlannerLayout layout = make_planner_layout(w, h, g_settings.show_hints);

    if (status == xplm_MouseDown) {
        if (g_planner.pending != kPendingNone) return 1;
        const int button = hit_planner_button(lx, ly, layout);
        if (button >= 0) {
            activate_planner_button(button);
            return 1;
        }
        if (layout.info.contains(lx, ly) || layout.bar.contains(lx, ly)) return 1;
        update_placement_from_screen(lx, ly, w, h);
        g_planner.down_x = static_cast<int>(lx);
        g_planner.down_y = static_cast<int>(ly);
        g_planner.last_x = static_cast<int>(lx);
        g_planner.last_y = static_cast<int>(ly);
        g_planner.drag_candidate = true;
        g_planner.dragging = false;
        return 1;
    }

    if (status == xplm_MouseDrag) {
        if (g_planner.pending != kPendingNone) return 1;
        if (!g_planner.drag_candidate) return 1;
        const int dx = static_cast<int>(lx) - g_planner.last_x;
        const int dy = static_cast<int>(ly) - g_planner.last_y;
        g_planner.last_x = static_cast<int>(lx);
        g_planner.last_y = static_cast<int>(ly);
        if (!g_planner.dragging) {
            const float ddx = static_cast<float>(g_planner.last_x - g_planner.down_x);
            const float ddy = static_cast<float>(g_planner.last_y - g_planner.down_y);
            if (ddx * ddx + ddy * ddy >= kDragThresholdPx * kDragThresholdPx) {
                g_planner.dragging = true;
            }
        }
        if (g_planner.dragging) {
            const TopDownView view = make_topdown_view(w, h);
            const Vec2 next =
                pan_target_by_pixels(view, static_cast<double>(dx), static_cast<double>(dy), w, h);
            g_planner.target_x = next.x;
            g_planner.target_z = next.z;
            refresh_planner_target_ground();
        }
        return 1;
    }

    if (status == xplm_MouseUp) {
        if (g_planner.pending != kPendingNone) return 1;
        if (g_planner.drag_candidate) {
            const bool was_dragging = g_planner.dragging;
            g_planner.drag_candidate = false;
            g_planner.dragging = false;
            if (!was_dragging) {
                update_placement_from_screen(lx, ly, w, h);
                g_planner.pending = kPendingConfirm;
            }
        }
        return 1;
    }
    return 1;
}

int planner_window_wheel(XPLMWindowID, int, int, int wheel, int clicks, void*) {
    if (!g_planner.active || g_planner.pending != kPendingNone) return 1;
    if (wheel != 0 || clicks == 0) return 1;
    const XPLMKeyFlags mods = XPLMGetModifierKeys();
    if ((mods & xplm_ShiftFlag) != 0) {
        change_planner_span(static_cast<double>(clicks) * 2.0);
    } else {
        change_planner_rotation(static_cast<double>(clicks) * 3.0);
    }
    return 1;
}

XPLMCursorStatus planner_window_cursor(XPLMWindowID, int, int, void*) {
    return xplm_CursorArrow;
}

int camera_control_callback(XPLMCameraPosition_t* out_position, int is_losing_control, void*) {
    if (is_losing_control || out_position == nullptr) {
        if (g_planner.active) {
            g_planner.camera_owned = false;
            if (g_planner.pending == kPendingNone) g_planner.pending = kPendingCancel;
        }
        return 0;
    }
    if (!g_planner.active) return 0;
    out_position->x = static_cast<float>(g_planner.target_x);
    out_position->y = static_cast<float>(g_planner.target_ground_y + g_planner.camera_height);
    out_position->z = static_cast<float>(g_planner.target_z);
    out_position->pitch = -90.0f;
    out_position->heading = static_cast<float>(g_planner.camera_yaw);
    out_position->roll = 0.0f;
    out_position->zoom = 1.0f;
    return 1;
}

int planner_key_sniffer(char, XPLMKeyFlags flags, char virtual_key, void*) {
    if (!g_planner.active) return 1;
    if (g_planner.pending != kPendingNone) return 0;
    const unsigned char vk = static_cast<unsigned char>(virtual_key);
    const bool down = (flags & xplm_DownFlag) != 0;
    const bool up = (flags & xplm_UpFlag) != 0;

    auto set_move_key = [&](bool& key) {
        if (down) key = true;
        if (up) key = false;
        return 0;
    };

    switch (vk) {
        case XPLM_VK_W:
            return set_move_key(g_planner.key_w);
        case XPLM_VK_A:
            return set_move_key(g_planner.key_a);
        case XPLM_VK_S:
            return set_move_key(g_planner.key_s);
        case XPLM_VK_D:
            return set_move_key(g_planner.key_d);
        case XPLM_VK_UP:
            return set_move_key(g_planner.key_up);
        case XPLM_VK_DOWN:
            return set_move_key(g_planner.key_down);
        case XPLM_VK_LEFT:
            return set_move_key(g_planner.key_left);
        case XPLM_VK_RIGHT:
            return set_move_key(g_planner.key_right);
        case XPLM_VK_RETURN:
        case XPLM_VK_ENTER:
        case XPLM_VK_NUMPAD_ENT:
            if (down) g_planner.pending = kPendingConfirm;
            return 0;
        case XPLM_VK_ESCAPE:
            if (down) g_planner.pending = kPendingCancel;
            return 0;
        case XPLM_VK_EQUAL:
        case XPLM_VK_ADD:
            if (down) change_planner_zoom(true);
            return 0;
        case XPLM_VK_MINUS:
        case XPLM_VK_SUBTRACT:
            if (down) change_planner_zoom(false);
            return 0;
        case XPLM_VK_LBRACE:
            if (down) change_planner_rotation(-5.0);
            return 0;
        case XPLM_VK_RBRACE:
            if (down) change_planner_rotation(5.0);
            return 0;
        default:
            return 1;
    }
}

void update_planner_frame(float elapsed_seconds) {
    if (!g_planner.active || g_planner.pending != kPendingNone) return;
    if (g_planner_window == nullptr) return;
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(g_planner_window, &left, &top, &right, &bottom);
    const float w = static_cast<float>(right - left);
    const float h = static_cast<float>(top - bottom);
    if (w <= 1.0f || h <= 1.0f) return;

    const float dt = std::clamp(elapsed_seconds, 0.0f, 0.1f);
    const float keyboard_step = 520.0f * g_settings.pan_speed * dt * (h / 900.0f);
    float drag_dx = 0.0f;
    float drag_dy = 0.0f;
    if (g_planner.key_a || g_planner.key_left) drag_dx += keyboard_step;
    if (g_planner.key_d || g_planner.key_right) drag_dx -= keyboard_step;
    if (g_planner.key_w || g_planner.key_up) drag_dy -= keyboard_step;
    if (g_planner.key_s || g_planner.key_down) drag_dy += keyboard_step;
    if (drag_dx != 0.0f || drag_dy != 0.0f) {
        const TopDownView view = make_topdown_view(w, h);
        const Vec2 next = pan_target_by_pixels(view, drag_dx, drag_dy, w, h);
        g_planner.target_x = next.x;
        g_planner.target_z = next.z;
        refresh_planner_target_ground();
    }

    if (!g_planner.drag_candidate && !g_planner.dragging) {
        float mx = 0.0f;
        float my = 0.0f;
        float mw = 0.0f;
        float mh = 0.0f;
        if (mouse_local_to_window(g_planner_window, mx, my, mw, mh)) {
            const PlannerLayout layout = make_planner_layout(w, h, g_settings.show_hints);
            if (hit_planner_button(mx, my, layout) < 0 && !layout.info.contains(mx, my) &&
                !layout.bar.contains(mx, my)) {
                update_placement_from_screen(mx, my, w, h);
            }
        }
    }

    if (g_planner.preview.left != nullptr && g_planner.place_valid) {
        set_truck_pair(g_planner.preview, Vec2{g_planner.place_x, g_planner.place_z},
                       g_planner.place_ground_y, g_planner.gate_yaw, g_planner.span);
    }
}

// --------------------------------------------------------------------------
// Transient notices (bilingual toast / error banner)
// --------------------------------------------------------------------------

void notice_window_draw(XPLMWindowID window_id, void*) {
    int left = 0;
    int top = 0;
    int right = 0;
    int bottom = 0;
    XPLMGetWindowGeometry(window_id, &left, &top, &right, &bottom);
    Canvas c{g_font, static_cast<float>(left), static_cast<float>(bottom),
             static_cast<float>(right - left), static_cast<float>(top - bottom)};
    const uint32_t accent = g_notice.error ? rgba(1.0f, 0.64f, 0.28f) : rgba(0.30f, 0.82f, 0.92f);
    c.rect(0.0f, 0.0f, c.w, c.h, rgba(0.035f, 0.060f, 0.090f, 0.96f));
    c.outline(0.0f, 0.0f, c.w, c.h, 1.0f, rgba(0.26f, 0.42f, 0.54f, 0.95f));
    c.rect(0.0f, 0.0f, 5.0f, c.h, accent);
    // Center the message in the full banner. 28 was a left padding, not the
    // banner's midpoint; using it as a center anchor put short notices partly
    // outside the background on the left.
    c.text_center(c.w * 0.5f, c.h * 0.5f, g_notice.font_px, rgba(0.95f, 0.97f, 1.0f),
                  g_notice.message);
}

int notice_window_mouse(XPLMWindowID, int, int, XPLMMouseStatus status, void*) {
    if (status == xplm_MouseDown) {
        g_notice.expires_at = 0.0;
        wake_flight_loop();
    }
    return 1;
}

void destroy_notice() {
    if (g_notice.window != nullptr) {
        XPLMDestroyWindow(g_notice.window);
    }
    g_notice = NoticeState{};
}

void show_notice_text(const std::string& message, bool error, double seconds) {
    if (!g_enabled) return;
    destroy_notice();
    int screen_left = 0;
    int screen_top = 0;
    int screen_right = 0;
    int screen_bottom = 0;
    XPLMGetScreenBoundsGlobal(&screen_left, &screen_top, &screen_right, &screen_bottom);
    const float sw = static_cast<float>(screen_right - screen_left);
    const float sh = static_cast<float>(screen_top - screen_bottom);
    if (sw < 200.0f || sh < 100.0f) return;

    const float measured =
        g_font != nullptr ? XPLMFontMeasureString(g_font, 15.0f, message.c_str()) : 0.0f;
    const NoticeBoxLayout notice = layout_notice_box(measured, sw);
    const float font_px = notice.font_px;
    const float width = notice.width;
    const float height = 58.0f;
    const int left = screen_left + static_cast<int>((sw - width) * 0.5f);
    const int top = screen_top - 64;
    const int bottom = top - static_cast<int>(height);
    XPLMCreateWindow_t params = {};
    params.structSize = sizeof(params);
    params.left = left;
    params.top = top;
    params.right = left + static_cast<int>(width);
    params.bottom = bottom;
    params.visible = 1;
    params.drawWindowFunc = notice_window_draw;
    params.handleMouseClickFunc = notice_window_mouse;
    params.decorateAsFloatingWindow = xplm_WindowDecorationNone;
    params.layer = xplm_WindowLayerGrowlNotifications;
    params.contentType = xplm_WindowContentTypePanelGraphics;
    const XPLMWindowID window = XPLMCreateWindowEx(&params);
    if (window == nullptr) {
        WG_ERROR("Could not create notice window.");
        return;
    }
    g_notice.window = window;
    g_notice.message = message;
    g_notice.error = error;
    g_notice.font_px = font_px;
    g_notice.expires_at = static_cast<double>(XPLMGetElapsedTime()) + seconds;
    wake_flight_loop();
}

void show_notice(UiText key, bool error) {
    show_notice_text(text(key, resolve_language(g_settings.language, g_host_language)), error,
                     error ? 6.5 : 3.2);
}

// --------------------------------------------------------------------------
// Instance and asset helpers
// --------------------------------------------------------------------------

bool build_rigged_truck_asset(const fs::path& source_path, const fs::path& cache_dir,
                              const TurretRigSpec& rig, const char* model_key,
                              fs::path& out_path) {
    std::error_code ec;
    const std::uintmax_t source_size = fs::file_size(source_path, ec);
    if (ec || source_size != rig.source_size_bytes) {
        WG_WARN("Unsupported built-in Striker revision for %s (size=%llu, expected=%zu); "
                "using static model.",
                model_key, static_cast<unsigned long long>(source_size), rig.source_size_bytes);
        return false;
    }
    std::ifstream input(source_path, std::ios::binary);
    if (!input) {
        WG_WARN("Could not read built-in Striker asset for local rig: %s",
                path_utf8(source_path).c_str());
        return false;
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    const std::string source = buffer.str();
    std::string rigged;
    std::string error;
    if (!rig_truck_obj_text(source, rig, rigged, error)) {
        WG_WARN("Could not rig %s: %s; using static model.", path_utf8(source_path).c_str(),
                error.c_str());
        return false;
    }
    std::string with_textures;
    if (!rewrite_rig_texture_paths(rigged, source_path.parent_path(), cache_dir, with_textures,
                                   error)) {
        WG_WARN("Could not redirect textures for %s: %s; using static model.",
                path_utf8(source_path).c_str(), error.c_str());
        return false;
    }
    fs::create_directories(cache_dir, ec);
    if (ec) {
        WG_WARN("Could not create turret rig cache directory %s: %s; using static model.",
                path_utf8(cache_dir).c_str(), ec.message().c_str());
        return false;
    }
    out_path = cache_dir / fs::u8path(path_utf8(source_path.stem()) + "_watergate_rig.obj");
    std::ofstream output(out_path, std::ios::binary | std::ios::trunc);
    if (output) {
        output.write(with_textures.data(), static_cast<std::streamsize>(with_textures.size()));
        output.flush();
    }
    if (!output || !output.good()) {
        WG_WARN("Could not write turret rig cache %s; using static model.",
                path_utf8(out_path).c_str());
        return false;
    }
    WG_INFO("Built local animated turret OBJ (%zu bytes): %s", with_textures.size(),
            path_utf8(out_path).c_str());
    return true;
}

bool ensure_truck_assets(TruckModel model) {
    TruckAssets& assets = g_truck_assets[static_cast<std::size_t>(truck_model_index(model))];
    if (assets.attempted) return assets.ok;
    assets.attempted = true;
    assets.ok = false;
    assets.turret_animated = false;

    const TruckModelInfo& info = truck_model_info(model);
    const fs::path directory = g_xplane_root / "Resources" / "default scenery" / "airport scenery" /
                               "Common_Elements" / "fire_department";
    const char* const filenames[2] = {info.left_asset, info.right_asset};
    std::array<fs::path, 2> original_paths;
    for (int i = 0; i < 2; ++i) {
        original_paths[static_cast<std::size_t>(i)] = directory / fs::u8path(filenames[i]);
        if (!fs::exists(original_paths[static_cast<std::size_t>(i)])) {
            WG_ERROR("Built-in fire truck model not found for %s: %s", info.key,
                     path_utf8(original_paths[static_cast<std::size_t>(i)]).c_str());
            return false;
        }
    }

    std::array<fs::path, 2> load_paths = original_paths;
    bool use_animation = false;
    if (const TurretRigSpec* rig = truck_turret_rig(model)) {
        const fs::path cache_dir = g_plugin_root / "cache" / "turret_rig";
        std::array<fs::path, 2> rig_paths;
        bool rigged = true;
        for (int i = 0; i < 2; ++i) {
            if (!build_rigged_truck_asset(original_paths[static_cast<std::size_t>(i)], cache_dir,
                                          *rig, info.key, rig_paths[static_cast<std::size_t>(i)])) {
                rigged = false;
                break;
            }
        }
        if (rigged) {
            load_paths = rig_paths;
            use_animation = true;
        }
    }

    auto load_pair = [&](const std::array<fs::path, 2>& paths) {
        for (int i = 0; i < 2; ++i) {
            const fs::path& path = paths[static_cast<std::size_t>(i)];
            const std::string path_string = path_utf8(path);
            XPLMObjectRef& object = (i == 0) ? assets.left : assets.right;
            object = XPLMLoadObject(path_string.c_str());
            if (object == nullptr) {
                WG_ERROR("XPLMLoadObject failed for built-in fire truck %s (%s): %s", info.key,
                         use_animation ? "animated rig" : "static", path_string.c_str());
                if (assets.left != nullptr) XPLMUnloadObject(assets.left);
                if (assets.right != nullptr) XPLMUnloadObject(assets.right);
                assets.left = nullptr;
                assets.right = nullptr;
                return false;
            }
            WG_INFO("Loaded built-in fire truck model=%s side=%s mode=%s: %s", info.key,
                    i == 0 ? "left/green" : "right/red",
                    use_animation ? "animated-rig" : "static", path_string.c_str());
        }
        return true;
    };

    bool loaded = load_pair(load_paths);
    if (!loaded && use_animation) {
        WG_WARN("Animated turret OBJ failed to load for %s; falling back to the stock static pair.",
                info.key);
        use_animation = false;
        loaded = load_pair(original_paths);
    }
    if (!loaded) return false;
    assets.turret_animated = use_animation;
    assets.ok = true;
    WG_INFO("Truck pair ready: model=%s turret=%s nozzle forward=%.4fm lateral=%.5fm height=%.5fm",
            info.key, use_animation ? "animated" : "static", info.nozzle_forward_m,
            info.nozzle_lateral_m, info.nozzle_height_m);
    return true;
}

bool ensure_emitter_assets() {
    if (g_emitter_assets_attempted) return g_emitter_assets_ok;
    g_emitter_assets_attempted = true;
    g_emitter_assets_ok = false;
    struct AssetLoad {
        fs::path path;
        XPLMObjectRef* object;
        const char* label;
    };
    AssetLoad assets[] = {
        {g_emitter_path, &g_emitter_obj, "nozzle jet emitter"},
        {g_bow_emitter_path, &g_bow_obj, "rainbow emitter"},
    };
    const auto unload_partial = [&]() {
        for (AssetLoad& asset : assets) {
            if (*asset.object != nullptr) {
                XPLMUnloadObject(*asset.object);
                *asset.object = nullptr;
            }
        }
    };
    for (const AssetLoad& asset : assets) {
        const std::string path = path_utf8(asset.path);
        if (!fs::exists(asset.path)) {
            WG_ERROR("Particle emitter object not found for %s: %s", asset.label, path.c_str());
            unload_partial();
            return false;
        }
        *asset.object = XPLMLoadObject(path.c_str());
        if (*asset.object == nullptr) {
            WG_ERROR("XPLMLoadObject failed for %s: %s", asset.label, path.c_str());
            unload_partial();
            return false;
        }
        WG_INFO("Loaded %s: %s", asset.label, path.c_str());
    }
    g_emitter_assets_ok = true;
    return true;
}

void unload_assets() {
    for (TruckAssets& assets : g_truck_assets) {
        if (assets.left != nullptr) XPLMUnloadObject(assets.left);
        if (assets.right != nullptr) XPLMUnloadObject(assets.right);
        assets = TruckAssets{};
    }
    if (g_emitter_obj != nullptr) XPLMUnloadObject(g_emitter_obj);
    if (g_bow_obj != nullptr) XPLMUnloadObject(g_bow_obj);
    g_emitter_obj = nullptr;
    g_bow_obj = nullptr;
    g_emitter_assets_attempted = false;
    g_emitter_assets_ok = false;
}

bool create_truck_pair(TruckModel model, TruckPair& pair) {
    if (!ensure_truck_assets(model)) return false;
    const TruckAssets& assets =
        g_truck_assets[static_cast<std::size_t>(truck_model_index(model))];
    const char* no_datarefs[] = {nullptr};
    const char* turret_datarefs[] = {kTurretYawDref, kTurretPitchDref, nullptr};
    const char** datarefs = assets.turret_animated ? turret_datarefs : no_datarefs;
    pair.left = XPLMCreateInstance(assets.left, datarefs);
    pair.right = XPLMCreateInstance(assets.right, datarefs);
    pair.turret_animated = assets.turret_animated;
    if (pair.left == nullptr || pair.right == nullptr) {
        WG_ERROR("XPLMCreateInstance failed for fire truck model %s (%s).",
                 truck_model_info(model).key,
                 assets.turret_animated ? "animated rig" : "static");
        destroy_truck_pair(pair);
        return false;
    }
    XPLMInstanceSetAutoShift(pair.left);
    XPLMInstanceSetAutoShift(pair.right);
    return true;
}

bool create_emitter_pair_for(TruckPair& pair, XPLMObjectRef object) {
    const char* emitter_datarefs[] = {
        kSpraySpeedDref, kSprayElevationDref, kSprayCoreDref, kSprayMistDref,
        kSprayJetTtlDref, kSprayBreakupDref, nullptr,
    };
    pair.left = XPLMCreateInstance(object, emitter_datarefs);
    pair.right = XPLMCreateInstance(object, emitter_datarefs);
    if (pair.left == nullptr || pair.right == nullptr) {
        WG_ERROR("XPLMCreateInstance failed for a water emitter.");
        destroy_emitter_pair(pair);
        return false;
    }
    XPLMInstanceSetAutoShift(pair.left);
    XPLMInstanceSetAutoShift(pair.right);
    return true;
}

bool create_emitter_pair(TruckPair& pair) {
    if (!ensure_emitter_assets()) return false;
    return create_emitter_pair_for(pair, g_emitter_obj);
}

bool create_bow_instance(XPLMInstanceRef& instance) {
    if (!ensure_emitter_assets()) return false;
    const char* bow_datarefs[] = {kBowStrengthDref, kBowSizeDref, kBowRadianceDref, nullptr};
    instance = XPLMCreateInstance(g_bow_obj, bow_datarefs);
    if (instance == nullptr) {
        WG_ERROR("XPLMCreateInstance failed for the rainbow emitter.");
        return false;
    }
    XPLMInstanceSetAutoShift(instance);
    return true;
}

bool create_spray_instances(GateState& gate) {
    if (!create_emitter_pair(gate.emitters)) return false;
    if (!create_bow_instance(gate.bow)) {
        destroy_spray_instances(gate);
        return false;
    }
    return true;
}

void destroy_truck_pair(TruckPair& pair) {
    if (pair.left != nullptr) XPLMDestroyInstance(pair.left);
    if (pair.right != nullptr) XPLMDestroyInstance(pair.right);
    pair.left = nullptr;
    pair.right = nullptr;
    pair.turret_animated = false;
}

void destroy_emitter_pair(TruckPair& pair) {
    if (pair.left != nullptr) XPLMDestroyInstance(pair.left);
    if (pair.right != nullptr) XPLMDestroyInstance(pair.right);
    pair.left = nullptr;
    pair.right = nullptr;
}

void destroy_spray_instances(GateState& gate) {
    destroy_emitter_pair(gate.emitters);
    if (gate.bow != nullptr) {
        XPLMDestroyInstance(gate.bow);
        gate.bow = nullptr;
    }
}

void set_instance_position(XPLMInstanceRef instance, double x, double y, double z, double pitch,
                           double heading, double roll, const float* data) {
    if (instance == nullptr) return;
    XPLMDrawInfo_t info = {};
    info.structSize = sizeof(info);
    info.x = static_cast<float>(x);
    info.y = static_cast<float>(y);
    info.z = static_cast<float>(z);
    info.pitch = static_cast<float>(pitch);
    info.heading = static_cast<float>(normalize_heading(heading));
    info.roll = static_cast<float>(roll);
    static const float dummy_data[1] = {0.0f};
    XPLMInstanceSetPosition(instance, &info, data != nullptr ? data : dummy_data);
}

void set_truck_pair(TruckPair& pair, Vec2 centre, double fallback_ground, double gate_heading,
                    double span) {
    if (pair.left == nullptr || pair.right == nullptr) return;
    const GateLayout layout = compute_gate_layout(centre, gate_heading, span);
    double left_ground = fallback_ground;
    double right_ground = fallback_ground;
    probe_ground(layout.left.x, layout.left.z, left_ground);
    probe_ground(layout.right.x, layout.right.z, right_ground);
    const float rest_pose[2] = {0.0f, 0.0f};
    set_instance_position(pair.left, layout.left.x, left_ground, layout.left.z, 0.0,
                          layout.left_heading_deg, 0.0,
                          pair.turret_animated ? rest_pose : nullptr);
    set_instance_position(pair.right, layout.right.x, right_ground, layout.right.z, 0.0,
                          layout.right_heading_deg, 0.0,
                          pair.turret_animated ? rest_pose : nullptr);
}

void set_active_truck_instances(const GateLayout& layout, double left_ground,
                                double right_ground) {
    const float left_pose[2] = {static_cast<float>(g_gate.turret[0].current_yaw_deg),
                                static_cast<float>(g_gate.turret[0].current_pitch_deg)};
    const float right_pose[2] = {static_cast<float>(g_gate.turret[1].current_yaw_deg),
                                 static_cast<float>(g_gate.turret[1].current_pitch_deg)};
    set_instance_position(g_gate.trucks.left, layout.left.x, left_ground, layout.left.z, 0.0,
                          layout.left_heading_deg, 0.0,
                          g_gate.trucks.turret_animated ? left_pose : nullptr);
    set_instance_position(g_gate.trucks.right, layout.right.x, right_ground, layout.right.z, 0.0,
                          layout.right_heading_deg, 0.0,
                          g_gate.trucks.turret_animated ? right_pose : nullptr);
}

Vec3 read_local_wind() {
    Vec3 wind;
    if (g_dr_wind_x != nullptr) wind.x = static_cast<double>(XPLMGetDataf(g_dr_wind_x));
    if (g_dr_wind_y != nullptr) wind.y = static_cast<double>(XPLMGetDataf(g_dr_wind_y));
    if (g_dr_wind_z != nullptr) wind.z = static_cast<double>(XPLMGetDataf(g_dr_wind_z));
    if (!std::isfinite(wind.x) || !std::isfinite(wind.y) || !std::isfinite(wind.z)) {
        return Vec3{};
    }
    const double speed = std::sqrt(wind.x * wind.x + wind.y * wind.y + wind.z * wind.z);
    if (speed > kMaxWindSpeedMps) {
        const double scale = kMaxWindSpeedMps / speed;
        wind.x *= scale;
        wind.y *= scale;
        wind.z *= scale;
    }
    return wind;
}

void update_bow_effect() {
    if (!g_gate.active || g_gate.bow == nullptr) return;
    BowVisualInput input;
    input.tracked = g_gate.spraying && g_dr_sun_pitch != nullptr;
    input.strength = static_cast<double>(g_settings.rainbow_strength);
    input.arc_height_m = g_gate.arc_height;
    input.mist_presence = static_cast<double>(g_gate.bow_mist_presence);
    if (input.tracked) {
        input.sun_pitch_deg = static_cast<double>(XPLMGetDataf(g_dr_sun_pitch));
    }
    const BowVisual visual = evaluate_bow_visual(input);
    double centre_x = 0.0;
    double centre_y = 0.0;
    double centre_z = 0.0;
    XPLMWorldToLocal(g_gate.center_lat, g_gate.center_lon, g_gate.center_alt, &centre_x, &centre_y,
                     &centre_z);
    Vec3 anchor{centre_x, centre_y + g_gate.arc_height, centre_z};
    if (g_gate.bow_anchor_valid) anchor = g_gate.bow_anchor_local;
    // The anchor is the opacity-weighted visible mist crown (between the two
    // jets). The pre-coloured arc is the upper part of the billboard, so put
    // its crown at the anchor rather than leaving the billboard centre at
    // ground level. Do not let the billboard origin sink into the ground for
    // extreme downward trims.
    const double origin_x = anchor.x;
    const double origin_z = anchor.z;
    const double origin_y =
        std::max(centre_y + 0.05, anchor.y - static_cast<double>(visual.radius_m));
    // Order must match DATAREFS in water_gate_rainbow.pss: strength (alpha),
    // size_m, radiance (emissive). The last two use the HDR headroom that the
    // old 0..1 alpha-only control did not have.
    const float bow_data[3] = {visual.opacity, visual.size_m, visual.emissive};
    set_instance_position(g_gate.bow, origin_x, origin_y, origin_z, 0.0, 0.0, 0.0, bow_data);

    const double now = static_cast<double>(XPLMGetElapsedTime());
    const bool changed =
        !g_gate.bow_log_initialized ||
        std::fabs(static_cast<double>(visual.opacity - g_gate.bow_last_logged.opacity)) > 0.005 ||
        std::fabs(static_cast<double>(visual.emissive - g_gate.bow_last_logged.emissive)) > 0.05 ||
        std::fabs(visual.daylight - g_gate.bow_last_logged.daylight) > 0.005 ||
        std::fabs(static_cast<double>(visual.size_m - g_gate.bow_last_logged.size_m)) > 0.05 ||
        std::fabs(anchor.x - g_gate.bow_anchor_logged.x) > 0.02 ||
        std::fabs(anchor.y - g_gate.bow_anchor_logged.y) > 0.02 ||
        std::fabs(anchor.z - g_gate.bow_anchor_logged.z) > 0.02;
    if (changed && now - g_gate.bow_logged_at >= 0.5) {
        WG_INFO("Bow fx: slider=%.0f%% sun=%.1fdeg daylight=%.3f mist=%.3f alpha=%.3f "
                "emissive=%.2f size=%.2fm anchor=(%+.2f,%+.2f,%+.2fm) rel-gate "
                "(all headings equal).",
                g_settings.rainbow_strength * 100.0f, input.sun_pitch_deg, visual.daylight,
                g_gate.bow_mist_presence, visual.opacity, visual.emissive, visual.size_m,
                anchor.x - centre_x, anchor.y - centre_y, anchor.z - centre_z);
        g_gate.bow_last_logged = visual;
        g_gate.bow_anchor_logged = anchor;
        g_gate.bow_logged_at = now;
        g_gate.bow_log_initialized = true;
    }
}

void update_gate_instances(bool log_aim) {
    if (!g_gate.active) return;
    double cx = 0.0;
    double cy = 0.0;
    double cz = 0.0;
    XPLMWorldToLocal(g_gate.center_lat, g_gate.center_lon, g_gate.center_alt, &cx, &cy, &cz);
    double centre_ground = cy;
    probe_ground(cx, cz, centre_ground);
    const GateLayout layout =
        compute_gate_layout(Vec2{cx, cz}, g_gate.gate_yaw, g_gate.span);
    double left_ground = centre_ground;
    double right_ground = centre_ground;
    probe_ground(layout.left.x, layout.left.z, left_ground);
    probe_ground(layout.right.x, layout.right.z, right_ground);
    set_active_truck_instances(layout, left_ground, right_ground);

    if (!g_gate.spraying || g_gate.emitters.left == nullptr || g_gate.emitters.right == nullptr ||
        g_gate.bow == nullptr) {
        update_bow_effect();
        return;
    }

    const int intensity = std::clamp(g_settings.spray_intensity, 0, kSprayIntensityCount - 1);
    const double apex_y = centre_ground + g_gate.arc_height;
    const Vec3 wind = read_local_wind();

    const TruckModelInfo& truck_info = truck_model_info(g_settings.truck_model);
    const auto apply_truck_tuning = [&](const WindAim& base, const TruckWaterTuning& tuning) {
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
        DragApexState apex = drag_apex_state(tuned.launch_velocity_mps, wind, kJetDragPerSecond);
        if (apex.time_s > 0.0 && std::isfinite(apex.time_s)) {
            tuned.time_to_apex_s = apex.time_s;
            tuned.apex_velocity_mps = apex.velocity;
            return tuned;
        }
        // The UI ranges should always produce an upward apex; keep a safe
        // fallback if external weather/wind makes a trimmed launch invalid.
        return base;
    };

    WindAim left_aim;
    WindAim right_aim;
    double left_nozzle_x = 0.0;
    double left_nozzle_y = 0.0;
    double left_nozzle_z = 0.0;
    double right_nozzle_x = 0.0;
    double right_nozzle_y = 0.0;
    double right_nozzle_z = 0.0;
    int left_turret_iterations = 0;
    int right_turret_iterations = 0;

    if (g_gate.trucks.turret_animated) {
        const TurretRigSpec* rig = truck_turret_rig(g_settings.truck_model);
        if (rig == nullptr) {
            WG_ERROR("Animated truck instance has no turret rig specification.");
            update_bow_effect();
            return;
        }
        const TurretAimSolution left_solution =
            solve_turret_aim(truck_info, *rig, layout.left_heading_deg, layout.left,
                             left_ground, Vec2{cx, cz}, apex_y, wind, g_settings.trucks[0],
                             kJetDragPerSecond);
        const TurretAimSolution right_solution =
            solve_turret_aim(truck_info, *rig, layout.right_heading_deg, layout.right,
                             right_ground, Vec2{cx, cz}, apex_y, wind, g_settings.trucks[1],
                             kJetDragPerSecond);
        if (!left_solution.valid || !right_solution.valid) {
            WG_WARN("Turret aim produced no valid solution; emitter positions left unchanged.");
            update_bow_effect();
            return;
        }
        left_aim = left_solution.aim;
        right_aim = right_solution.aim;
        left_turret_iterations = left_solution.iterations;
        right_turret_iterations = right_solution.iterations;
        const auto world_mouth = [](const Vec3& local, double heading_deg, double ground,
                                    double origin_x, double origin_z, double& out_x, double& out_y,
                                    double& out_z) {
            const double heading = heading_deg * kDegToRad;
            const double c = std::cos(heading);
            const double s = std::sin(heading);
            out_x = origin_x + local.x * c - local.z * s;
            out_y = ground + local.y;
            out_z = origin_z + local.x * s + local.z * c;
        };
        world_mouth(left_solution.mouth_local, layout.left_heading_deg, left_ground,
                    layout.left.x, layout.left.z, left_nozzle_x, left_nozzle_y, left_nozzle_z);
        world_mouth(right_solution.mouth_local, layout.right_heading_deg, right_ground,
                    layout.right.x, layout.right.z, right_nozzle_x, right_nozzle_y,
                    right_nozzle_z);

        const TurretAngles left_angles = left_solution.angles;
        const TurretAngles right_angles = right_solution.angles;
        if (!g_gate.turret_motion_initialized) {
            g_gate.turret[0].current_yaw_deg = left_angles.yaw_deg;
            g_gate.turret[0].current_pitch_deg = left_angles.pitch_deg;
            g_gate.turret[1].current_yaw_deg = right_angles.yaw_deg;
            g_gate.turret[1].current_pitch_deg = right_angles.pitch_deg;
            g_gate.turret_motion_initialized = true;
        }
        g_gate.turret[0].target_yaw_deg = left_angles.yaw_deg;
        g_gate.turret[0].target_pitch_deg = left_angles.pitch_deg;
        g_gate.turret[1].target_yaw_deg = right_angles.yaw_deg;
        g_gate.turret[1].target_pitch_deg = right_angles.pitch_deg;
        set_active_truck_instances(layout, left_ground, right_ground);
        if (!left_solution.converged || !right_solution.converged) {
            WG_WARN("Turret aim did not fully converge (L %d iters %.4f/%.4f, R %d iters "
                    "%.4f/%.4f); using last iterate.",
                    left_solution.iterations, left_angles.yaw_deg, left_angles.pitch_deg,
                    right_solution.iterations, right_angles.yaw_deg, right_angles.pitch_deg);
        }
    } else {
        const TruckNozzleOffset left_nozzle =
            truck_nozzle_offset(truck_info, layout.left_heading_deg);
        const TruckNozzleOffset right_nozzle =
            truck_nozzle_offset(truck_info, layout.right_heading_deg);
        const double nozzle_height = static_cast<double>(truck_info.nozzle_height_m);
        left_nozzle_x = layout.left.x + left_nozzle.x;
        left_nozzle_z = layout.left.z + left_nozzle.z;
        left_nozzle_y = left_ground + nozzle_height;
        right_nozzle_x = layout.right.x + right_nozzle.x;
        right_nozzle_z = layout.right.z + right_nozzle.z;
        right_nozzle_y = right_ground + nozzle_height;
        const WindAim left_base = drag_apex_aim(
            Vec3{cx - left_nozzle_x, apex_y - left_nozzle_y, cz - left_nozzle_z}, wind,
            kJetDragPerSecond);
        const WindAim right_base = drag_apex_aim(
            Vec3{cx - right_nozzle_x, apex_y - right_nozzle_y, cz - right_nozzle_z}, wind,
            kJetDragPerSecond);
        if (left_base.speed_mps <= 0.0 || right_base.speed_mps <= 0.0) {
            WG_WARN("Water aim produced a non-positive speed; emitter positions left unchanged.");
            update_bow_effect();
            return;
        }
        left_aim = apply_truck_tuning(left_base, g_settings.trucks[0]);
        right_aim = apply_truck_tuning(right_base, g_settings.trucks[1]);
    }
    float left_core_rate = kEmitterCoreRates[intensity] * g_settings.trucks[0].stream_scale;
    float left_mist_rate = kEmitterMistRates[intensity] * g_settings.trucks[0].mist_scale;
    float left_breakup_rate =
        kEmitterBreakupRates[intensity] * g_settings.trucks[0].mist_scale;
    float right_core_rate = kEmitterCoreRates[intensity] * g_settings.trucks[1].stream_scale;
    float right_mist_rate = kEmitterMistRates[intensity] * g_settings.trucks[1].mist_scale;
    float right_breakup_rate =
        kEmitterBreakupRates[intensity] * g_settings.trucks[1].mist_scale;

    // PSS sub-emitters scale this shared reference lifetime: 1.0× for the
    // stream, 2.05× for breakup drops, 2.25× for mist. The layers therefore
    // cross-fade around the apex at the same normalized ages for every arc.
    const float left_ttl = static_cast<float>(
        std::clamp(left_aim.time_to_apex_s * kJetLifeMultiplier + kJetLifePaddingS, 0.6, 9.8));
    const float right_ttl = static_cast<float>(
        std::clamp(right_aim.time_to_apex_s * kJetLifeMultiplier + kJetLifePaddingS, 0.6, 9.8));
    // MAX_PARTICLES is a shared pool for both truck instances of each type.
    // Extremely high per-truck trims and a long arc could otherwise
    // over-subscribe it; scale both rates down slightly rather than letting
    // the sim drop particles unpredictably at the hard cap. Pre-apex mist and
    // breakup particles still occupy their pool while their alpha is zero.
    const auto cap_rate_pair = [](float& left_rate, float& right_rate, double life_multiplier,
                                  double left_life, double right_life) {
        const double demand =
            1.05 * 1.04 * life_multiplier *
            (static_cast<double>(left_rate) * left_life +
             static_cast<double>(right_rate) * right_life);
        if (demand > 15500.0) {
            const float reduce = static_cast<float>(15500.0 / demand);
            left_rate *= reduce;
            right_rate *= reduce;
        }
    };
    cap_rate_pair(left_core_rate, right_core_rate, 1.0, left_ttl, right_ttl);
    cap_rate_pair(left_mist_rate, right_mist_rate, kMistLifeMultiplier, left_ttl, right_ttl);
    cap_rate_pair(left_breakup_rate, right_breakup_rate, kBreakupLifeMultiplier, left_ttl, right_ttl);
    // The bow is an additive glint in the water mist, not a separate sky
    // prop. Drive its visibility from the final (post-budget-cap) mist rates
    // actually sent to the two emitters. At standard settings 150/s each
    // normalizes to 1; zero mist on both trucks removes the bow completely.
    g_gate.bow_mist_presence =
        static_cast<float>(bow_mist_presence(left_mist_rate, right_mist_rate, kEmitterMistRates[1]));
    // Place the coloured arc on the visible mist, not on a fixed ground
    // anchor. Each truck's mean mist path uses the PSS drag/gravity curves
    // after its actual (wind-compensated, individually trimmed) launch; the
    // two crown samples are combined by their final actual mist flow rates.
    const double left_mist_ttl_s = kMistLifeMultiplier * static_cast<double>(left_ttl);
    const double right_mist_ttl_s = kMistLifeMultiplier * static_cast<double>(right_ttl);
    const MistCrownSample left_mist = evaluate_mist_crown(
        left_aim.launch_velocity_mps, wind, left_mist_ttl_s);
    const MistCrownSample right_mist = evaluate_mist_crown(
        right_aim.launch_velocity_mps, wind, right_mist_ttl_s);
    if (left_mist.valid && right_mist.valid) {
        const Vec3 left_crown{left_nozzle_x + left_mist.displacement_m.x,
                              left_nozzle_y + left_mist.displacement_m.y,
                              left_nozzle_z + left_mist.displacement_m.z};
        const Vec3 right_crown{right_nozzle_x + right_mist.displacement_m.x,
                               right_nozzle_y + right_mist.displacement_m.y,
                               right_nozzle_z + right_mist.displacement_m.z};
        g_gate.bow_anchor_local = combine_mist_crowns(
            left_crown, right_crown, static_cast<double>(left_mist_rate),
            static_cast<double>(right_mist_rate));
        g_gate.bow_anchor_valid = true;
    } else {
        g_gate.bow_anchor_local = Vec3{cx, centre_ground + g_gate.arc_height, cz};
        g_gate.bow_anchor_valid = false;
        WG_WARN("Mist crown sample invalid; using the nominal apex for the bow anchor.");
    }
    const float left_data[6] = {
        static_cast<float>(left_aim.speed_mps), static_cast<float>(left_aim.elevation_deg),
        left_core_rate, left_mist_rate, left_ttl, left_breakup_rate,
    };
    const float right_data[6] = {
        static_cast<float>(right_aim.speed_mps), static_cast<float>(right_aim.elevation_deg),
        right_core_rate, right_mist_rate, right_ttl, right_breakup_rate,
    };
    set_instance_position(g_gate.emitters.left, left_nozzle_x, left_nozzle_y, left_nozzle_z, 0.0,
                          left_aim.heading_deg, 0.0, left_data);
    set_instance_position(g_gate.emitters.right, right_nozzle_x, right_nozzle_y, right_nozzle_z,
                          0.0, right_aim.heading_deg, 0.0, right_data);

    update_bow_effect();
    g_gate.aim_wind_mps = wind;
    if (!log_aim) return;
    const double now = static_cast<double>(XPLMGetElapsedTime());
    if (now - g_gate.aim_logged_at < 0.85) return;
    g_gate.aim_logged_at = now;
    const double wind_speed = std::sqrt(wind.x * wind.x + wind.y * wind.y + wind.z * wind.z);
    const double wind_to =
        wind_speed > 0.05 ? normalize_heading(std::atan2(wind.x, -wind.z) / kDegToRad) : 0.0;
    WG_INFO("Water aim: span=%.1f arc=%.1f | L speed=%.2f pitch=%.2f apex=%.2f life=%.2f rates "
            "core=%.0f mist=%.0f breakup=%.0f | R speed=%.2f pitch=%.2f apex=%.2f life=%.2f rates "
            "core=%.0f mist=%.0f breakup=%.0f | wind=%.1f m/s toward %.0f deg | trims "
            "L[%.2fx,%+.1fdeg,%.2fx,%.2fx] R[%.2fx,%+.1fdeg,%.2fx,%.2fx] | turret "
            "L yaw=%+.2f pitch=%.2f iters=%d R yaw=%+.2f pitch=%.2f iters=%d",
            g_gate.span, g_gate.arc_height, left_aim.speed_mps, left_aim.elevation_deg,
            left_aim.time_to_apex_s, left_ttl, left_core_rate, left_mist_rate, left_breakup_rate,
            right_aim.speed_mps, right_aim.elevation_deg, right_aim.time_to_apex_s, right_ttl,
            right_core_rate, right_mist_rate, right_breakup_rate, wind_speed, wind_to,
            g_settings.trucks[0].speed_scale,
            g_settings.trucks[0].elevation_offset_deg, g_settings.trucks[0].stream_scale,
            g_settings.trucks[0].mist_scale, g_settings.trucks[1].speed_scale,
            g_settings.trucks[1].elevation_offset_deg, g_settings.trucks[1].stream_scale,
            g_settings.trucks[1].mist_scale, g_gate.turret[0].target_yaw_deg,
            g_gate.turret[0].target_pitch_deg, left_turret_iterations,
            g_gate.turret[1].target_yaw_deg, g_gate.turret[1].target_pitch_deg,
            right_turret_iterations);
}

bool advance_turret_motion(double elapsed_seconds) {
    if (!g_gate.active || !g_gate.spraying || !g_gate.trucks.turret_animated ||
        !g_gate.turret_motion_initialized) {
        return false;
    }
    constexpr double kTurretFollowTauS = 0.18;
    const double dt = std::clamp(elapsed_seconds, 0.0, 0.25);
    if (!(dt > 0.0)) return false;
    const double alpha = 1.0 - std::exp(-dt / kTurretFollowTauS);
    bool moved = false;
    for (TurretMotionState& turret : g_gate.turret) {
        const double yaw_delta =
            normalize_signed_deg(turret.target_yaw_deg - turret.current_yaw_deg);
        const double pitch_delta = turret.target_pitch_deg - turret.current_pitch_deg;
        if (std::fabs(yaw_delta) > 0.01 || std::fabs(pitch_delta) > 0.01) {
            moved = true;
        }
        if (std::fabs(yaw_delta) <= 0.02) {
            turret.current_yaw_deg = turret.target_yaw_deg;
        } else {
            turret.current_yaw_deg =
                normalize_signed_deg(turret.current_yaw_deg + yaw_delta * alpha);
        }
        if (std::fabs(pitch_delta) <= 0.02) {
            turret.current_pitch_deg = turret.target_pitch_deg;
        } else {
            turret.current_pitch_deg += pitch_delta * alpha;
        }
    }
    if (!moved) return false;
    double cx = 0.0;
    double cy = 0.0;
    double cz = 0.0;
    XPLMWorldToLocal(g_gate.center_lat, g_gate.center_lon, g_gate.center_alt, &cx, &cy, &cz);
    double centre_ground = cy;
    probe_ground(cx, cz, centre_ground);
    const GateLayout layout =
        compute_gate_layout(Vec2{cx, cz}, g_gate.gate_yaw, g_gate.span);
    double left_ground = centre_ground;
    double right_ground = centre_ground;
    probe_ground(layout.left.x, layout.left.z, left_ground);
    probe_ground(layout.right.x, layout.right.z, right_ground);
    set_active_truck_instances(layout, left_ground, right_ground);
    return true;
}

void apply_gate_settings_now() {
    update_gate_instances(true);
}

// --------------------------------------------------------------------------
// Gate lifecycle and planner lifecycle
// --------------------------------------------------------------------------

void remove_gate(bool announce) {
    if (!g_gate.active) return;
    destroy_spray_instances(g_gate);
    destroy_truck_pair(g_gate.trucks);
    g_gate = GateState{};
    update_menu_state();
    if (announce) show_notice(UiText::ToastGateRemoved, false);
    wake_flight_loop();
    WG_INFO("Water gate removed.");
}

void toggle_spray() {
    if (!g_enabled || !g_gate.active) return;
    if (g_gate.spraying) {
        destroy_spray_instances(g_gate);
        g_gate.spraying = false;
        update_menu_state();
        show_notice(UiText::ToastSprayPaused, false);
        wake_flight_loop();
        WG_INFO("Water spray paused.");
        return;
    }
    if (!create_spray_instances(g_gate)) {
        show_notice(UiText::ErrMissingEmitter, true);
        return;
    }
    g_gate.spraying = true;
    g_gate.spray_started_at = static_cast<double>(XPLMGetElapsedTime());
    g_gate.turret_motion_initialized = false;
    update_gate_instances(true);
    update_menu_state();
    show_notice(UiText::ToastSprayResumed, false);
    wake_flight_loop();
    WG_INFO("Water spray resumed.");
}

void finish_planning(int pending) {
    if (!g_planner.active) return;
    PlannerState state = g_planner;
    if (state.camera_owned) {
        XPLMDontControlCamera();
    }
    g_planner.active = false;
    g_planner.camera_owned = false;
    g_planner.preview = TruckPair{};
    if (g_planner_window != nullptr) {
        if (XPLMHasKeyboardFocus(g_planner_window)) {
            XPLMTakeKeyboardFocus(nullptr);
        }
        XPLMDestroyWindow(g_planner_window);
        g_planner_window = nullptr;
    }
    g_planner = PlannerState{};

    if (pending != kPendingConfirm) {
        destroy_truck_pair(state.preview);
        update_menu_state();
        wake_flight_loop();
        WG_INFO("Placement cancelled.");
        return;
    }

    if (!ensure_emitter_assets()) {
        destroy_truck_pair(state.preview);
        update_menu_state();
        show_notice(UiText::ErrMissingEmitter, true);
        wake_flight_loop();
        return;
    }

    GateState next;
    next.active = true;
    next.spraying = true;
    next.center_lat = 0.0;
    next.center_lon = 0.0;
    next.center_alt = 0.0;
    XPLMLocalToWorld(state.place_x, state.place_ground_y, state.place_z, &next.center_lat,
                     &next.center_lon, &next.center_alt);
    next.gate_yaw = normalize_heading(state.gate_yaw);
    next.span = state.span;
    next.arc_height = state.arc_height;
    next.spray_started_at = static_cast<double>(XPLMGetElapsedTime());
    next.trucks = state.preview;
    state.preview = TruckPair{};

    if (!create_spray_instances(next)) {
        destroy_truck_pair(next.trucks);
        update_menu_state();
        show_notice(UiText::ErrAssetLoad, true);
        wake_flight_loop();
        return;
    }

    g_gate = next;
    update_gate_instances(true);
    show_notice(UiText::ToastGatePlaced, false);
    update_menu_state();
    wake_flight_loop();
    WG_INFO("Gate placed at %.7f, %.7f, %.2f m MSL heading=%.1f span=%.1f arc=%.1f",
            g_gate.center_lat, g_gate.center_lon, g_gate.center_alt, g_gate.gate_yaw,
            g_gate.span, g_gate.arc_height);
}

void start_planning() {
    if (!g_enabled || g_planner.active) return;
    if (g_gate.active) return;
    if (g_settings_window != nullptr) {
        close_settings_window();
    }
    if (!ensure_truck_assets(g_settings.truck_model)) {
        show_notice(UiText::ErrMissingTruck, true);
        return;
    }
    if (g_dr_local_x == nullptr || g_dr_local_z == nullptr || g_dr_psi == nullptr) {
        WG_ERROR("Required aircraft position datarefs were not found.");
        show_notice(UiText::ErrAssetLoad, true);
        return;
    }
    destroy_notice();

    const double aircraft_x = XPLMGetDatad(g_dr_local_x);
    const double aircraft_z = XPLMGetDatad(g_dr_local_z);
    double ground_y = (g_dr_local_y != nullptr) ? XPLMGetDatad(g_dr_local_y) : 0.0;
    probe_ground(aircraft_x, aircraft_z, ground_y);
    const double aircraft_heading = static_cast<double>(XPLMGetDataf(g_dr_psi));

    g_planner = PlannerState{};
    g_planner.active = true;
    g_planner.span = std::clamp(static_cast<double>(g_settings.gate_span_m),
                                static_cast<double>(kMinGateSpanM),
                                static_cast<double>(kMaxGateSpanM));
    g_planner.arc_height = std::clamp(static_cast<double>(g_settings.arc_height_m),
                                      static_cast<double>(kMinArcHeightM),
                                      static_cast<double>(kMaxArcHeightM));
    g_planner.target_x = aircraft_x;
    g_planner.target_z = aircraft_z;
    g_planner.target_ground_y = ground_y;
    g_planner.camera_yaw = normalize_heading(aircraft_heading);
    g_planner.gate_yaw = normalize_heading(aircraft_heading + 90.0);
    g_planner.place_x = aircraft_x;
    g_planner.place_z = aircraft_z;
    g_planner.place_ground_y = ground_y;
    g_planner.place_valid = true;

    int screen_left = 0;
    int screen_top = 0;
    int screen_right = 0;
    int screen_bottom = 0;
    XPLMGetScreenBoundsGlobal(&screen_left, &screen_top, &screen_right, &screen_bottom);
    const float screen_w = static_cast<float>(screen_right - screen_left);
    const float screen_h = static_cast<float>(screen_top - screen_bottom);
    g_planner.camera_height = initial_camera_height(g_planner.span, screen_w, screen_h);

    XPLMCreateWindow_t params = {};
    params.structSize = sizeof(params);
    params.left = screen_left;
    params.top = screen_top;
    params.right = screen_right;
    params.bottom = screen_bottom;
    params.visible = 1;
    params.drawWindowFunc = planner_window_draw;
    params.handleMouseClickFunc = planner_window_mouse;
    params.handleCursorFunc = planner_window_cursor;
    params.handleMouseWheelFunc = planner_window_wheel;
    params.decorateAsFloatingWindow = xplm_WindowDecorationNone;
    params.layer = xplm_WindowLayerFlightOverlay;
    params.contentType = xplm_WindowContentTypePanelGraphics;
    g_planner_window = XPLMCreateWindowEx(&params);
    if (g_planner_window == nullptr) {
        WG_ERROR("Could not create the overhead planner window.");
        g_planner = PlannerState{};
        show_notice(UiText::ErrAssetLoad, true);
        return;
    }
    if (!create_truck_pair(g_settings.truck_model, g_planner.preview)) {
        XPLMDestroyWindow(g_planner_window);
        g_planner_window = nullptr;
        g_planner = PlannerState{};
        show_notice(UiText::ErrMissingTruck, true);
        return;
    }
    set_truck_pair(g_planner.preview, Vec2{g_planner.place_x, g_planner.place_z},
                   g_planner.place_ground_y, g_planner.gate_yaw, g_planner.span);
    g_planner.camera_owned = true;
    XPLMControlCamera(xplm_ControlCameraUntilViewChanges, camera_control_callback, nullptr);
    update_menu_state();
    wake_flight_loop();
    WG_INFO("Placement started at aircraft local (%.1f, %.1f), ground %.2f, yaw %.1f.",
            aircraft_x, aircraft_z, ground_y, aircraft_heading);
}

// --------------------------------------------------------------------------
// Menu and deferred work scheduling
// --------------------------------------------------------------------------

void wake_flight_loop() {
    if (g_flight_loop != nullptr) {
        XPLMScheduleFlightLoop(g_flight_loop, -1.0f, 1);
    }
}

void update_menu_state() {
    if (g_menu == nullptr) return;
    const UiLanguage lang = resolve_language(g_settings.language, g_host_language);
    if (g_plugins_menu != nullptr && g_menu_container >= 0) {
        XPLMSetMenuItemName(g_plugins_menu, g_menu_container, text(UiText::MenuRoot, lang), 1);
    }
    const bool planning = g_planner.active;
    const bool gate = g_gate.active;
    if (g_menu_indices[0] >= 0) {
        XPLMSetMenuItemName(g_menu, g_menu_indices[0], text(UiText::MenuPlace, lang), 1);
        XPLMEnableMenuItem(g_menu, g_menu_indices[0], g_enabled && !planning && !gate ? 1 : 0);
    }
    if (g_menu_indices[1] >= 0) {
        XPLMSetMenuItemName(g_menu, g_menu_indices[1], text(UiText::MenuRemove, lang), 1);
        XPLMEnableMenuItem(g_menu, g_menu_indices[1], g_enabled && gate && !planning ? 1 : 0);
    }
    if (g_menu_indices[2] >= 0) {
        const UiText spray_label =
            (gate && !g_gate.spraying) ? UiText::MenuResumeSpray : UiText::MenuPauseSpray;
        XPLMSetMenuItemName(g_menu, g_menu_indices[2], text(spray_label, lang), 1);
        XPLMEnableMenuItem(g_menu, g_menu_indices[2], g_enabled && gate && !planning ? 1 : 0);
        XPLMCheckMenuItem(g_menu, g_menu_indices[2],
                          gate ? (g_gate.spraying ? xplm_Menu_Checked : xplm_Menu_Unchecked)
                               : xplm_Menu_NoCheck);
    }
    if (g_menu_indices[3] >= 0) {
        XPLMSetMenuItemName(g_menu, g_menu_indices[3], text(UiText::MenuSettings, lang), 1);
        XPLMEnableMenuItem(g_menu, g_menu_indices[3], g_enabled ? 1 : 0);
    }
}

void menu_handler(void*, void* item) {
    if (!g_enabled) return;
    const intptr_t action = reinterpret_cast<intptr_t>(item);
    switch (action) {
        case kActionPlace:
            start_planning();
            break;
        case kActionRemove:
            remove_gate(true);
            break;
        case kActionSpray:
            toggle_spray();
            break;
        case kActionSettings:
            open_settings_window();
            break;
        default:
            break;
    }
}

void create_menu_if_needed() {
    if (g_menu != nullptr) return;
    g_plugins_menu = XPLMFindPluginsMenu();
    if (g_plugins_menu == nullptr) {
        WG_ERROR("X-Plane Plugins menu was not found.");
        return;
    }
    const UiLanguage lang = resolve_language(g_settings.language, g_host_language);
    g_menu_container =
        XPLMAppendMenuItem(g_plugins_menu, text(UiText::MenuRoot, lang), nullptr, 1);
    if (g_menu_container < 0) {
        WG_ERROR("Could not add the Water Gate item to the Plugins menu.");
        g_menu_container = -1;
        return;
    }
    g_menu = XPLMCreateMenu("WaterGate", g_plugins_menu, g_menu_container, menu_handler, nullptr);
    if (g_menu == nullptr) {
        WG_ERROR("Could not create the Water Gate submenu.");
        XPLMRemoveMenuItem(g_plugins_menu, g_menu_container);
        g_menu_container = -1;
        return;
    }
    g_menu_indices[0] = XPLMAppendMenuItem(
        g_menu, text(UiText::MenuPlace, lang),
        reinterpret_cast<void*>(static_cast<intptr_t>(kActionPlace)), 1);
    g_menu_indices[1] = XPLMAppendMenuItem(
        g_menu, text(UiText::MenuRemove, lang),
        reinterpret_cast<void*>(static_cast<intptr_t>(kActionRemove)), 1);
    g_menu_indices[2] = XPLMAppendMenuItem(
        g_menu, text(UiText::MenuPauseSpray, lang),
        reinterpret_cast<void*>(static_cast<intptr_t>(kActionSpray)), 1);
    g_menu_indices[3] = XPLMAppendMenuItem(
        g_menu, text(UiText::MenuSettings, lang),
        reinterpret_cast<void*>(static_cast<intptr_t>(kActionSettings)), 1);
}

void destroy_menu() {
    if (g_menu != nullptr) {
        XPLMDestroyMenu(g_menu);
        g_menu = nullptr;
    }
    if (g_plugins_menu != nullptr && g_menu_container >= 0) {
        XPLMRemoveMenuItem(g_plugins_menu, g_menu_container);
    }
    g_plugins_menu = nullptr;
    g_menu_container = -1;
    g_menu_indices[0] = g_menu_indices[1] = g_menu_indices[2] = g_menu_indices[3] = -1;
}

float flight_loop_callback(float elapsed_since_last_call, float, int, void*) {
    if (g_settings_close_requested) {
        close_settings_window();
    }

    if (g_planner.active) {
        if (g_planner.pending == kPendingConfirm) {
            finish_planning(kPendingConfirm);
        } else if (g_planner.pending == kPendingCancel) {
            finish_planning(kPendingCancel);
        } else {
            update_planner_frame(elapsed_since_last_call);
        }
    }

    if (g_gate.active && g_gate.spraying) {
        bool auto_stopped = false;
        if (g_settings.auto_stop_seconds > 0.0f) {
            const double now = static_cast<double>(XPLMGetElapsedTime());
            if (now - g_gate.spray_started_at >= static_cast<double>(g_settings.auto_stop_seconds)) {
                destroy_spray_instances(g_gate);
                g_gate.spraying = false;
                auto_stopped = true;
                update_menu_state();
                show_notice(UiText::ToastAutoStopped, false);
                WG_INFO("Water spray stopped by the automatic timer.");
            }
        }
        if (!auto_stopped) {
            const Vec3 wind = read_local_wind();
            const double dx = wind.x - g_gate.aim_wind_mps.x;
            const double dy = wind.y - g_gate.aim_wind_mps.y;
            const double dz = wind.z - g_gate.aim_wind_mps.z;
            if (dx * dx + dy * dy + dz * dz > 0.12 * 0.12) {
                update_gate_instances(true);
            }
            advance_turret_motion(elapsed_since_last_call);
            update_bow_effect();
        }
    }

    if (g_notice.window != nullptr &&
        static_cast<double>(XPLMGetElapsedTime()) >= g_notice.expires_at) {
        destroy_notice();
    }

    if (g_settings_close_requested) return -1.0f;
    if (g_planner.active) return -1.0f;
    if (g_gate.active && g_gate.spraying) return 0.05f;
    if (g_notice.window != nullptr) return 0.1f;
    return 0.0f;
}

// --------------------------------------------------------------------------
// X-Plane resources: datarefs, fonts, probe, flight loop
// --------------------------------------------------------------------------

bool register_custom_datarefs() {
    const char* names[kCustomDatarefCount] = {
        kSpraySpeedDref,   kSprayElevationDref, kSprayCoreDref, kSprayMistDref,
        kSprayJetTtlDref, kSprayBreakupDref,   kBowStrengthDref, kBowSizeDref,
        kBowRadianceDref,  kTurretYawDref,     kTurretPitchDref,
    };
    bool all_ok = true;
    for (int i = 0; i < kCustomDatarefCount; ++i) {
        g_custom_drs[i] = XPLMRegisterDataAccessor(
            names[i], xplmType_Float, 0,
            nullptr, nullptr, custom_dataref_getter, nullptr,
            nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
            nullptr, nullptr, nullptr, nullptr);
        if (g_custom_drs[i] == nullptr) {
            WG_ERROR("Could not register dataref %s", names[i]);
            all_ok = false;
        }
    }
    return all_ok;
}

void unregister_custom_datarefs() {
    for (int i = 0; i < kCustomDatarefCount; ++i) {
        if (g_custom_drs[i] != nullptr) {
            XPLMUnregisterDataAccessor(g_custom_drs[i]);
            g_custom_drs[i] = nullptr;
        }
    }
}

void find_required_datarefs() {
    g_dr_local_x = XPLMFindDataRef("sim/flightmodel/position/local_x");
    g_dr_local_y = XPLMFindDataRef("sim/flightmodel/position/local_y");
    g_dr_local_z = XPLMFindDataRef("sim/flightmodel/position/local_z");
    g_dr_psi = XPLMFindDataRef("sim/flightmodel/position/psi");
    g_dr_hfov = XPLMFindDataRef("sim/graphics/view/field_of_view_deg");
    g_dr_vfov = XPLMFindDataRef("sim/graphics/view/vertical_field_of_view_deg");
    g_dr_wind_x = XPLMFindDataRef("sim/weather/aircraft/wind_now_x_msc");
    g_dr_wind_y = XPLMFindDataRef("sim/weather/aircraft/wind_now_y_msc");
    g_dr_wind_z = XPLMFindDataRef("sim/weather/aircraft/wind_now_z_msc");
    g_dr_sun_pitch = XPLMFindDataRef("sim/graphics/scenery/sun_pitch_degrees");
    if (g_dr_hfov == nullptr) WG_WARN("field_of_view_deg dataref not found; using 70 degrees.");
    if (g_dr_vfov == nullptr) WG_WARN("vertical_field_of_view_deg dataref not found; deriving it.");
    if (g_dr_wind_x == nullptr || g_dr_wind_y == nullptr || g_dr_wind_z == nullptr) {
        WG_WARN("Local wind datarefs not found; spray wind effect disabled.");
    }
    if (g_dr_sun_pitch == nullptr) {
        WG_WARN("Sun pitch dataref not found; rainbow effect disabled.");
    }
}

void initialize_font() {
    if (g_font != nullptr) {
        XPLMDestroyFont(g_font);
        g_font = nullptr;
    }
    g_font = XPLMCreateFont(xplm_CharSetUnicode);
    if (g_font == nullptr) {
        WG_ERROR("XPLMCreateFont failed; native text will not be available.");
        return;
    }

    const fs::path candidates[] = {
        g_xplane_root / "Resources" / "fonts" / "NotoSansCJK-SC-Regular.otf",
        fs::u8path("C:/Windows/Fonts/msyh.ttc"),
        fs::u8path("C:/Windows/Fonts/simhei.ttf"),
        g_xplane_root / "Resources" / "fonts" / "DejaVuSans.ttf",
        g_xplane_root / "Resources" / "fonts" / "Roboto-Regular.ttf",
    };
    for (const fs::path& path : candidates) {
        std::error_code ec;
        if (!fs::exists(path, ec)) continue;
        const std::string path_utf8_string = path_utf8(path);
        if (XPLMFontAddFace(g_font, path_utf8_string.c_str())) {
            WG_INFO("Loaded UI font: %s", path_utf8_string.c_str());
            return;
        }
    }
    WG_ERROR("No usable UI font face could be loaded.");
}

void cleanup_runtime() {
    g_enabled = false;

    if (g_settings_window != nullptr) {
        close_settings_window();
    }
    if (g_planner.active) {
        finish_planning(kPendingCancel);
    }
    destroy_notice();
    if (g_gate.active) {
        remove_gate(false);
    }

    if (g_key_sniffer_registered) {
        XPLMUnregisterKeySniffer(planner_key_sniffer, 1, nullptr);
        g_key_sniffer_registered = false;
    }
    if (g_flight_loop != nullptr) {
        XPLMDestroyFlightLoop(g_flight_loop);
        g_flight_loop = nullptr;
    }
    if (g_probe != nullptr) {
        XPLMDestroyProbe(g_probe);
        g_probe = nullptr;
    }
    unload_assets();
    unregister_custom_datarefs();
    g_dr_local_x = g_dr_local_y = g_dr_local_z = g_dr_psi = nullptr;
    g_dr_hfov = g_dr_vfov = nullptr;
    g_dr_wind_x = g_dr_wind_y = g_dr_wind_z = nullptr;
    g_dr_sun_pitch = nullptr;
    if (g_font != nullptr) {
        XPLMDestroyFont(g_font);
        g_font = nullptr;
    }
}

void forget_world_state() {
    if (!g_enabled) return;
    if (g_planner.active) finish_planning(kPendingCancel);
    if (g_gate.active) remove_gate(false);
}

}  // namespace

// --------------------------------------------------------------------------
// X-Plane plugin entry points
// --------------------------------------------------------------------------

PLUGIN_API int XPluginStart(char* out_name, char* out_signature, char* out_description) {
    std::strcpy(out_name, "Water Gate");
    std::strcpy(out_signature, "com.watergate.plugin");
    std::strcpy(out_description, "Bilingual water salute plugin for X-Plane 12.");

    initialize_paths();
    g_host_language = static_cast<int>(XPLMGetLanguage());
    load_settings_file();
    create_menu_if_needed();
    update_menu_state();
    WG_INFO("WaterGate %s starting. X-Plane root: %s", kPluginVersion,
            path_utf8(g_xplane_root).c_str());
    WG_INFO("Plugin root: %s", path_utf8(g_plugin_root).c_str());
    return 1;
}

PLUGIN_API int XPluginEnable(void) {
    if (g_enabled) return 1;
    WG_INFO("XPluginEnable");
    register_custom_datarefs();
    find_required_datarefs();
    initialize_font();
    g_probe = XPLMCreateProbe(xplm_ProbeY);
    if (g_probe == nullptr) WG_ERROR("XPLMCreateProbe failed.");
    XPLMCreateFlightLoop_t loop_params = {};
    loop_params.structSize = sizeof(loop_params);
    loop_params.phase = xplm_FlightLoop_Phase_BeforeFlightModel;
    loop_params.callbackFunc = flight_loop_callback;
    loop_params.refcon = nullptr;
    g_flight_loop = XPLMCreateFlightLoop(&loop_params);
    if (g_flight_loop == nullptr) WG_ERROR("XPLMCreateFlightLoop failed.");
    if (XPLMRegisterKeySniffer(planner_key_sniffer, 1, nullptr)) {
        g_key_sniffer_registered = true;
    } else {
        WG_ERROR("XPLMRegisterKeySniffer failed.");
    }
    g_enabled = true;
    update_menu_state();
    return 1;
}

PLUGIN_API void XPluginDisable(void) {
    WG_INFO("XPluginDisable");
    cleanup_runtime();
    update_menu_state();
}

PLUGIN_API void XPluginStop(void) {
    WG_INFO("XPluginStop");
    cleanup_runtime();
    destroy_menu();
}

PLUGIN_API void XPluginReceiveMessage(XPLMPluginID, int message, void* param) {
    if (!g_enabled) return;
    switch (message) {
        case XPLM_MSG_PLANE_LOADED:
        case XPLM_MSG_PLANE_UNLOADED:
            if (reinterpret_cast<intptr_t>(param) == 0) {
                WG_INFO("User aircraft changed; clearing any active gate.");
                forget_world_state();
            }
            break;
        case XPLM_MSG_AIRPORT_LOADED:
        case XPLM_MSG_SCENERY_LOADED:
            WG_INFO("World location/scenery changed; clearing any active gate.");
            forget_world_state();
            break;
        default:
            break;
    }
}
