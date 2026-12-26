#pragma once

#include <cstdint>

namespace watergate {

// Keep these values aligned with the settings file; do not renumber them.
enum class LanguageSetting : int {
    Auto = 0,
    Chinese = 1,
    English = 2,
};

enum class UiLanguage {
    Chinese,
    English,
};

// X-Plane's xplm_Language_Chinese enum value. Kept here as a plain integer so
// this module (and its unit tests) do not need to include X-Plane headers.
constexpr int kXPlaneLanguageChinese = 10;

inline UiLanguage resolve_language(LanguageSetting setting, int host_language_code) {
    switch (setting) {
        case LanguageSetting::Chinese:
            return UiLanguage::Chinese;
        case LanguageSetting::English:
            return UiLanguage::English;
        case LanguageSetting::Auto:
        default:
            return host_language_code == kXPlaneLanguageChinese ? UiLanguage::Chinese
                                                                : UiLanguage::English;
    }
}

// X-macro keeps the two translations next to each other so a language can
// never silently lose a key. Keep format specifiers identical in both forms.
#define WATERGATE_TEXT_TABLE(X)                                                          \
    X(MenuRoot, "过水门", "Water Gate")                                                  \
    X(MenuPlace, "放置水门…", "Place Water Gate…")                                       \
    X(MenuRemove, "移除水门", "Remove Water Gate")                                       \
    X(MenuPauseSpray, "暂停喷水", "Pause Spray")                                         \
    X(MenuResumeSpray, "继续喷水", "Resume Spray")                                       \
    X(MenuSettings, "设置…", "Settings…")                                                \
    X(SettingsTitle, "过水门设置", "Water Gate Settings")                                \
    X(SettingsApplyHint, "更改在保存后生效", "Changes apply when you save")               \
    X(SectionWaterGate, "水门", "WATER GATE")                                            \
    X(SectionTruckModel, "消防车型", "FIRE TRUCK MODEL")                                 \
    X(TruckModelHint, "左右车辆成对切换", "Both trucks change together")                 \
    X(TruckModelSmall, "小型消防车", "Small fire truck")                                 \
    X(TruckModelStriker4x4, "Striker 4×4", "Striker 4×4")                                \
    X(TruckModelStriker6x6, "Striker 6×6", "Striker 6×6")                                \
    X(TruckModelStriker8x8, "Striker 8×8", "Striker 8×8")                                \
    X(SectionCamera, "视角与显示", "CAMERA & DISPLAY")                                   \
    X(SectionLanguage, "语言", "LANGUAGE")                                               \
    X(LabelGateSpan, "水门跨度", "Gate span")                                            \
    X(LabelArcHeight, "水柱弧高", "Water arc height")                                    \
    X(LabelSprayIntensity, "水柱强度", "Spray intensity")                                \
    X(LabelRainbowStrength, "雾虹强度", "Mist bow strength")                             \
    X(IntensityLight, "轻柔", "Light")                                                   \
    X(IntensityStandard, "标准", "Standard")                                             \
    X(IntensityHeavy, "浓密", "Heavy")                                                   \
    X(LabelAutoStop, "自动停喷", "Auto-stop spray")                                      \
    X(LabelPanSpeed, "视角平移速度", "Pan speed")                                        \
    X(LabelZoomSpeed, "视角缩放速度", "Zoom speed")                                      \
    X(LabelShowHints, "显示视角操作提示", "Show control hints")                           \
    X(SectionTruckTuning, "左右车辆水柱微调", "PER-TRUCK WATER TUNING")                   \
    X(TruckTuningHint, "1.00× / 0° 为自动瞄准", "1.00× / 0° = auto aim")                  \
    X(TruckLeftTitle, "左车 · 1 号", "Left truck · #1")                                   \
    X(TruckRightTitle, "右车 · 2 号", "Right truck · #2")                                 \
    X(LabelTruckSpeed, "水柱速度", "Stream speed")                                        \
    X(LabelTruckElevation, "仰角偏移", "Elevation trim")                                  \
    X(LabelTruckStreamDensity, "水柱密度", "Core density")                                \
    X(LabelTruckMistDensity, "水雾密度", "Mist density")                                  \
    X(LanguageAuto, "自动（跟随 X-Plane）", "Auto (follow X-Plane)")                    \
    X(LanguageChinese, "简体中文", "简体中文")                                           \
    X(LanguageEnglish, "English", "English")                                             \
    X(ButtonRestoreDefaults, "恢复默认", "Restore defaults")                             \
    X(ButtonCancel, "取消", "Cancel")                                                    \
    X(ButtonSaveClose, "保存并关闭", "Save & close")                                     \
    X(ValueContinuous, "持续", "Continuous")                                             \
    X(ValueSecondsFmt, "%.0f 秒", "%.0f s")                                              \
    X(ValueMetersFmt, "%.0f 米", "%.0f m")                                               \
    X(ValueSpeedFmt, "%.2f 倍", "%.2f×")                                                 \
    X(ValueSignedDegreesFmt, "%+.1f°", "%+.1f°")                                        \
    X(ValueDegreesFmt, "%.1f°", "%.1f°")                                                 \
    X(ValuePercentFmt, "%.0f%%", "%.0f%%")                                               \
    X(ValueOff, "关闭", "Off")                                                           \
    X(PlannerTitle, "放置水门", "PLACE WATER GATE")                                      \
    X(PlannerHintPointer, "移动鼠标选择水门中心", "Move the pointer to position the gate") \
    X(PlannerHintConfirm, "左键确认 · 拖动平移 · Esc 取消",                              \
      "Click to confirm · Drag to pan · Esc to cancel")                                  \
    X(PlannerHintAdjust, "滚轮旋转 · Shift+滚轮调宽 · +/− 缩放",                         \
      "Wheel rotates · Shift+wheel changes width · +/− zooms")                           \
    X(PlannerStatsFmt, "跨度 %.1f 米  ·  弧高 %.1f 米  ·  方向 %03.0f°",                 \
      "Span %.1f m  ·  Arc %.1f m  ·  Heading %03.0f°")                                  \
    X(ButtonZoomOut, "缩放 −", "Zoom −")                                                 \
    X(ButtonZoomIn, "缩放 +", "Zoom +")                                                  \
    X(ButtonWidthMinus, "宽度 −", "Width −")                                             \
    X(ButtonWidthPlus, "宽度 +", "Width +")                                              \
    X(ButtonRotateMinus, "旋转 −", "Rotate −")                                           \
    X(ButtonRotatePlus, "旋转 +", "Rotate +")                                            \
    X(ButtonConfirm, "确认放置", "Place Gate")                                           \
    X(ToastGatePlaced, "水门已放置，开始喷水", "Water gate placed. Spraying.")           \
    X(ToastGateRemoved, "水门已移除", "Water gate removed.")                              \
    X(ToastSprayPaused, "已暂停喷水", "Spray paused.")                                    \
    X(ToastSprayResumed, "已继续喷水", "Spray resumed.")                                  \
    X(ToastSettingsSaved, "设置已保存", "Settings saved.")                                \
    X(ToastAutoStopped, "喷水已自动停止", "Spray stopped automatically.")                 \
    X(ErrMissingTruck, "找不到游戏内置消防车资产，请验证 X-Plane 文件完整性。",           \
      "The built-in fire truck assets are missing. Verify the X-Plane installation.")      \
    X(ErrMissingEmitter, "找不到水柱粒子资源，请重新安装 Water Gate。",                    \
      "The water particle resources are missing. Reinstall Water Gate.")                  \
    X(ErrAssetLoad, "无法加载水门资产，详情见 Log.txt。",                                 \
      "Could not load Water Gate assets. See Log.txt for details.")                       \
    X(ErrSettingsSave, "设置保存失败，请检查写入权限。",                                   \
      "Could not save settings. Check write access.")

enum class UiText : std::uint32_t {
#define WATERGATE_TEXT_ENUM(id, zh, en) id,
    WATERGATE_TEXT_TABLE(WATERGATE_TEXT_ENUM)
#undef WATERGATE_TEXT_ENUM
        Count,
};

const char* text(UiText key, UiLanguage language);

}  // namespace watergate
