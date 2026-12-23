#include "ui_layout.h"

#include <algorithm>

namespace watergate {
namespace {

constexpr float kNoticeDefaultFontPx = 15.0f;
constexpr float kNoticeMinimumWidthPx = 340.0f;
constexpr float kNoticeScreenMarginPx = 18.0f;
constexpr float kNoticeHorizontalPaddingPx = 66.0f;
constexpr float kNoticeTextInsetPx = 52.0f;

}  // namespace

float fit_font_px(float preferred_px, float measured_width, float available_width) {
    if (!(preferred_px > 0.0f) || !(available_width > 0.0f) ||
        !(measured_width > available_width)) {
        return preferred_px;
    }
    return std::max(1.0f, preferred_px * available_width / measured_width);
}

NoticeBoxLayout layout_notice_box(float measured_width_at_default, float screen_width) {
    NoticeBoxLayout layout;
    const float maximum_width = std::max(1.0f, screen_width - 2.0f * kNoticeScreenMarginPx);
    const float desired_width =
        std::max(kNoticeMinimumWidthPx, measured_width_at_default + kNoticeHorizontalPaddingPx);
    layout.width = std::min(maximum_width, desired_width);
    layout.font_px = fit_font_px(kNoticeDefaultFontPx, measured_width_at_default,
                                 std::max(1.0f, layout.width - kNoticeTextInsetPx));
    return layout;
}

}  // namespace watergate
