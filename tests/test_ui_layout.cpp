#include "ui_layout.h"

#include <cmath>
#include <cstdio>

namespace {

int g_failures = 0;

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::printf("test_ui_layout.cpp:%d: CHECK(%s) failed\n", line, expression);
        ++g_failures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

bool near(float a, float b, float eps = 1.0e-4f) {
    return std::fabs(a - b) <= eps;
}

}  // namespace

int run_ui_layout_tests() {
    using namespace watergate;

    // Fitting is a no-op when there is room; otherwise the measured width
    // scales to the available width so the glyphs stay inside their box.
    CHECK(near(fit_font_px(15.0f, 280.0f, 320.0f), 15.0f));
    CHECK(near(fit_font_px(22.0f, 600.0f, 300.0f), 11.0f));
    CHECK(near(fit_font_px(15.0f, 0.0f, 320.0f), 15.0f));

    // Short toasts retain the established minimum width and do not shrink.
    const NoticeBoxLayout short_notice = layout_notice_box(150.0f, 2560.0f);
    CHECK(near(short_notice.width, 340.0f));
    CHECK(near(short_notice.font_px, 15.0f));

    // A long error on a narrow screen uses the available centered box and
    // shrinks its font instead of overflowing its background.
    const NoticeBoxLayout long_notice = layout_notice_box(5000.0f, 800.0f);
    CHECK(near(long_notice.width, 764.0f));  // 18 px margin per screen edge
    CHECK(long_notice.font_px < 15.0f);
    const float fitted_measured = 5000.0f * long_notice.font_px / 15.0f;
    CHECK(fitted_measured <= long_notice.width - 52.0f + 0.01f);

    // Regression: the 900-unit planner bar left the primary button's right
    // edge 6 units outside its parent. The required width contains both
    // 14-unit insets, all eight buttons and all seven 8-unit gaps.
    CHECK(near(planner_toolbar_required_width(), 920.0f));
    CHECK(kPlannerBarLogicalWidth >= planner_toolbar_required_width());

    // Relative to the aircraft nose, the green built-in truck is #1 (left)
    // and the red built-in truck is #2 (right).
    CHECK(truck_marker_color(0) == TruckMarkerColor::Green);
    CHECK(truck_marker_color(1) == TruckMarkerColor::Red);

    return g_failures;
}
