#pragma once

namespace watergate {

// Shrink text proportionally when its measured width exceeds the space it has.
// Layout authors should measure at preferred_px, then pass that measurement
// here instead of assuming a string fits a fixed-width panel.
float fit_font_px(float preferred_px, float measured_width, float available_width);

struct NoticeBoxLayout {
    float width = 340.0f;
    float font_px = 15.0f;
};

// Toast geometry for a screen of the given width. measured_width_at_default is
// a live XPLMFontMeasureString result at NoticeBoxLayout's default 15 px font.
// Long notices keep a minimum side margin and shrink their font rather than
// drawing outside their own background.
NoticeBoxLayout layout_notice_box(float measured_width_at_default, float screen_width);

// The planner toolbar's background must contain the inset, every button and
// all of the gaps. It is wider than the original 900-unit card because the
// 900-unit calculation placed the primary button 6 units past its right edge.
constexpr int kPlannerButtonCount = 8;
constexpr float kPlannerButtonLogicalWidths[kPlannerButtonCount] = {
    96.0f, 96.0f, 96.0f, 96.0f, 96.0f, 96.0f, 112.0f, 148.0f,
};
constexpr float kPlannerButtonGapLogical = 8.0f;
constexpr float kPlannerBarPaddingLogical = 14.0f;
constexpr float kPlannerBarLogicalWidth = 920.0f;

constexpr float planner_toolbar_required_width() {
    float width = 2.0f * kPlannerBarPaddingLogical;
    for (int i = 0; i < kPlannerButtonCount; ++i) {
        width += kPlannerButtonLogicalWidths[i];
        if (i + 1 < kPlannerButtonCount) width += kPlannerButtonGapLogical;
    }
    return width;
}

static_assert(kPlannerBarLogicalWidth >= planner_toolbar_required_width(),
              "Planner toolbar buttons must stay inside their parent bar");

// Settings columns and marker dots share the built-in truck identities:
// #1 is the green left truck and #2 is the red right truck (initially laid
// out relative to the aircraft-nose heading).
enum class TruckMarkerColor {
    Green,
    Red,
};

constexpr TruckMarkerColor truck_marker_color(int truck_index) {
    return truck_index == 0 ? TruckMarkerColor::Green : TruckMarkerColor::Red;
}

}  // namespace watergate
